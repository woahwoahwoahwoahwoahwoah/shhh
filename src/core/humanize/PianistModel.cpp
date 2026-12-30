#include "PianistModel.h"
#include "PianistKernels.h"
#include "core/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>

namespace Humanize {

namespace {
const pianist::Kernels& kernels() {
    static const bool fast = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
    return fast && !PianistModel::olderCpu ? pianist::avx2 : pianist::plain;
}

struct Tensor { std::vector<quint32> shape; std::vector<float> values; };

bool readTensors(const QString& path, std::map<std::string, Tensor>* out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024) return false;
    const QByteArray data = f.readAll();
    const char *p = data.constData(), *end = p + data.size();
    const auto take = [&](void* to, qsizetype n) {
        if (n < 0 || end - p < n) return false;
        std::memcpy(to, p, size_t(n));
        p += n;
        return true;
    };
    char magic[8];
    quint32 count = 0;
    if (!take(magic, 8) || std::memcmp(magic, "SHHHPNO1", 8) != 0 || !take(&count, 4) || count > 1000) return false;
    for (quint32 i = 0; i < count; ++i) {
        quint8 length = 0, dims = 0;
        if (!take(&length, 1)) return false;
        std::string name(length, '\0');
        if (!take(name.data(), length) || !take(&dims, 1) || dims == 0 || dims > 4) return false;
        Tensor t;
        t.shape.resize(dims);
        if (!take(t.shape.data(), dims * 4)) return false;
        quint64 size = 1;
        for (const quint32 d : t.shape) size *= d;
        if (size == 0 || size > 16 * 1024 * 1024) return false;
        t.values.resize(size_t(size));
        if (!take(t.values.data(), qsizetype(size * 4))) return false;
        for (const float v : t.values) if (!std::isfinite(v)) return false;
        out->emplace(std::move(name), std::move(t));
    }
    return p == end;
}

QString inCheckout(const QString& name) {
    QDir dir(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 5; ++up) {
        const QFileInfo fi(dir.filePath(QStringLiteral("third_party/machine-pianist-1.0/") + name));
        if (fi.isFile()) return fi.absoluteFilePath();
        if (!dir.cdUp()) break;
    }
    return {};
}
}

QString PianistModel::pathFor(int number) {
    const QString name = QStringLiteral("pianist-%1.bin").arg(number);
    const QFileInfo beside(Paths::shipped(QStringLiteral("humanization/") + name));
    return beside.isFile() ? beside.absoluteFilePath() : inCheckout(name);
}

bool PianistModel::available(QString* why) {
    for (const int number : kNumbers) {
        if (!pathFor(number).isEmpty()) continue;
        if (why)
            *why = QStringLiteral("The AI pianist's files aren't there. They come in the “app\\humanization” folder beside shhh.exe: "
                                  "keep that folder with shhh, or unpack shhh from its release zip again.");
        return false;
    }
    return true;
}

bool PianistModel::load(const QString& path, QString* error) {
    m_layers.clear();
    const auto fail = [&] {
        m_layers.clear();
        if (error) *error = QStringLiteral("The AI pianist's file %1 is damaged. Unpack shhh from its release zip again.").arg(QFileInfo(path).fileName());
        return false;
    };
    std::map<std::string, Tensor> all;
    if (!readTensors(path, &all)) return fail();
    const auto get = [&](const std::string& name, std::vector<quint32> shape, std::vector<float>* to) {
        const auto it = all.find(name);
        if (it == all.end() || it->second.shape != shape) return false;
        *to = std::move(it->second.values);
        return true;
    };
    int inputs = 3;
    for (int i = 0; all.contains("gru" + std::to_string(i) + ".forward.kernel"); ++i) {
        Layer layer;
        const std::string gru = "gru" + std::to_string(i), norm = "norm" + std::to_string(i);
        const auto& shape = all["gru" + std::to_string(i) + ".forward.kernel"].shape;
        if (shape.size() != 2 || shape[1] % 3 || shape[1] / 3 % 32) return fail();
        const quint32 in = quint32(inputs), units = shape[1] / 3;
        layer.inputs = inputs;
        layer.units = int(units);
        const auto way = [&](const std::string& which, Way* w) {
            std::vector<float> bias;
            if (!get(gru + which + ".kernel", {in, 3 * units}, &w->kernel) || !get(gru + which + ".recurrent_kernel", {units, 3 * units}, &w->recurrent)
                || !get(gru + which + ".bias", {2, 3 * units}, &bias)) return false;
            w->inBias.assign(bias.begin(), bias.begin() + 3 * units);
            w->backBias.assign(bias.begin() + 3 * units, bias.end());
            return true;
        };
        std::vector<float> gamma, beta, mean, variance;
        if (!way(".forward", &layer.forward) || !way(".backward", &layer.backward) || !get(norm + ".gamma", {2 * units}, &gamma)
            || !get(norm + ".beta", {2 * units}, &beta) || !get(norm + ".moving_mean", {2 * units}, &mean) || !get(norm + ".moving_variance", {2 * units}, &variance)) return fail();
        layer.scale.resize(2 * units);
        layer.shift.resize(2 * units);
        for (quint32 k = 0; k < 2 * units; ++k) {
            layer.scale[k] = gamma[k] / std::sqrt(variance[k] + 0.001f);
            layer.shift[k] = beta[k] - mean[k] * layer.scale[k];
        }
        m_layers.push_back(std::move(layer));
        inputs = int(2 * units);
    }
    if (m_layers.empty()) return fail();
    const auto dense = [&](const std::string& name, int outputs, Dense* d) {
        d->inputs = inputs;
        d->outputs = outputs;
        inputs = outputs;
        return get(name + ".kernel", {quint32(d->inputs), quint32(outputs)}, &d->kernel) && get(name + ".bias", {quint32(outputs)}, &d->bias);
    };
    const auto hidden = all.find("dense0.bias");
    if (hidden == all.end() || !dense("dense0", int(hidden->second.values.size()), &m_hidden) || !dense("dense1", 5, &m_out)) return fail();
    std::vector<float> xm, xs, ym, ys;
    if (!get("scaleX.mean", {3}, &xm) || !get("scaleX.scale", {3}, &xs) || !get("scaleY.mean", {5}, &ym) || !get("scaleY.scale", {5}, &ys)) return fail();
    std::copy(xm.begin(), xm.end(), m_inMean.begin());
    std::copy(xs.begin(), xs.end(), m_inScale.begin());
    std::copy(ym.begin(), ym.end(), m_outMean.begin());
    std::copy(ys.begin(), ys.end(), m_outScale.begin());
    m_pedalScale = ys[1] > 2 ? 127 : 1;
    return true;
}

bool PianistModel::perform(const std::vector<Event>& events, std::vector<Answer>* answers, const std::atomic_bool* cancel,
                           const std::function<void(double)>& progress) const {
    answers->clear();
    if (!loaded() || events.empty()) return false;
    const size_t length = std::max(size_t(kLength), events.size() + kQuiet);
    std::vector<float> now(length * 3), next;
    for (size_t t = 0; t < length; ++t) {
        const Event e = t < events.size() ? events[t] : Event{};
        now[3 * t] = (e.pitch - m_inMean[0]) / m_inScale[0];
        now[3 * t + 1] = (e.seconds - m_inMean[1]) / m_inScale[1];
        now[3 * t + 2] = (e.on - m_inMean[2]) / m_inScale[2];
    }
    const pianist::Kernels& k = kernels();
    std::atomic<size_t> done{0};
    std::atomic_bool stopped{false};
    const double whole = double(length) * 2 * double(m_layers.size());
    for (const Layer& layer : m_layers) {
        const int units = layer.units, width = 3 * units;
        next.assign(length * size_t(2 * units), 0.f);
        const auto run = [&](const Way& way, bool back, bool tells) {
            std::vector<float> in(size_t(width) + 16), rec(size_t(width) + 16), state(size_t(units), 0.f);
            for (size_t i = 0; i < length; ++i) {
                const size_t t = back ? length - 1 - i : i;
                k.project(now.data() + t * size_t(layer.inputs), layer.inputs, way.kernel.data(), width, way.inBias.data(), in.data());
                k.project(state.data(), units, way.recurrent.data(), width, way.backBias.data(), rec.data());
                k.step(in.data(), rec.data(), state.data(), units);
                float* to = next.data() + t * size_t(2 * units) + (back ? units : 0);
                const float *scale = layer.scale.data() + (back ? units : 0), *shift = layer.shift.data() + (back ? units : 0);
                for (int u = 0; u < units; ++u) to[u] = state[size_t(u)] * scale[u] + shift[u];
                if ((i & 255) != 255 && i + 1 != length) continue;
                done += (i & 255) + 1;
                if ((cancel && cancel->load(std::memory_order_relaxed)) || stopped) { stopped = true; return; }
                if (tells && progress) progress(double(done.load()) / whole);
            }
        };
        std::thread other([&] { run(layer.backward, true, false); });
        run(layer.forward, false, true);
        other.join();
        if (stopped) return false;
        now.swap(next);
    }
    const int inputs = m_hidden.inputs;
    std::vector<float> middle(size_t(m_hidden.outputs));
    answers->resize(events.size());
    for (size_t t = 0; t < events.size(); ++t) {
        const float* x = now.data() + t * size_t(inputs);
        k.project(x, inputs, m_hidden.kernel.data(), m_hidden.outputs, m_hidden.bias.data(), middle.data());
        Answer& a = (*answers)[t];
        for (int o = 0; o < 5; ++o) a[size_t(o)] = m_out.bias[size_t(o)];
        for (int h = 0; h < m_hidden.outputs; ++h) {
            if (!(middle[size_t(h)] > 0)) continue;
            for (int o = 0; o < 5; ++o) a[size_t(o)] += middle[size_t(h)] * m_out.kernel[size_t(h * 5 + o)];
        }
        for (int o = 0; o < 5; ++o) a[size_t(o)] = a[size_t(o)] * m_outScale[size_t(o)] + m_outMean[size_t(o)];
        for (const float v : a) if (!std::isfinite(v)) { answers->clear(); return false; }
    }
    if (progress) progress(1);
    return true;
}

}
