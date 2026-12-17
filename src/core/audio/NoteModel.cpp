#include "NoteModel.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QThread>
#include <QVersionNumber>
#include <algorithm>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <onnxruntime_c_api.h>

namespace Audio {

namespace {
constexpr const char* kInput = "serving_default_input_2:0";
constexpr const char* kNoteOutput = "StatefulPartitionedCall:1";    // how strongly each key sounds
constexpr const char* kOnsetOutput = "StatefulPartitionedCall:2";   // how strongly each key starts
constexpr int kKeys = 88;

// The runtime, loaded once and kept for as long as shhh runs (it isn't unloaded: its threads
// may outlive a session by a moment).
struct Runtime {
    const OrtApi* api = nullptr;
    QString version;
    bool vcMissing = false;
};
Runtime& runtime() { static Runtime r; return r; }
QMutex& runtimeLock() { static QMutex m; return m; }

#ifdef Q_OS_WIN
bool vcRuntimeAbsent() {
    for (const wchar_t* dll : {L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll", L"msvcp140_1.dll"}) {
        HMODULE h = LoadLibraryW(dll);
        if (!h) return true;
        FreeLibrary(h);
    }
    return false;
}
#endif

const OrtApi* loadRuntime(const QString& path, QString* error) {
    QMutexLocker lock(&runtimeLock());
    Runtime& r = runtime();
    if (r.api) return r.api;
#ifdef Q_OS_WIN
    const std::wstring native = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    HMODULE module = LoadLibraryExW(native.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        const DWORD code = GetLastError();
        r.vcMissing = code == ERROR_MOD_NOT_FOUND && vcRuntimeAbsent();
        if (r.vcMissing)
            *error = QStringLiteral("Audio Reader needs the Microsoft Visual C++ Redistributable (x64), which isn't installed on this PC. "
                                    "Install it from Microsoft (it's free), then try again.");
        else if (code == ERROR_BAD_EXE_FORMAT)
            *error = QStringLiteral("The note runtime (onnxruntime.dll) is damaged or isn't for 64-bit Windows. Reinstall shhh from its release zip.");
        else
            *error = QStringLiteral("The note runtime (onnxruntime.dll) couldn't be loaded (Windows error %1). Reinstall shhh from its release zip.").arg(code);
        return nullptr;
    }
    using GetBase = const OrtApiBase*(ORT_API_CALL*)();
    auto getBase = reinterpret_cast<GetBase>(reinterpret_cast<void (*)()>(GetProcAddress(module, "OrtGetApiBase")));
    const OrtApiBase* base = getBase ? getBase() : nullptr;
    const OrtApi* api = base ? base->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) {
        FreeLibrary(module);
        *error = base ? QStringLiteral("The note runtime is older than this shhh needs (ONNX Runtime %1 or later). Reinstall shhh from its release zip.")
                            .arg(QStringLiteral("1.%1").arg(ORT_API_VERSION))
                      : QStringLiteral("onnxruntime.dll isn't ONNX Runtime. Reinstall shhh from its release zip.");
        return nullptr;
    }
    r.api = api;
    r.vcMissing = false;
    r.version = QString::fromUtf8(base->GetVersionString());
    return api;
#else
    Q_UNUSED(path);
    *error = QStringLiteral("Audio Reader runs on Windows");
    return nullptr;
#endif
}

// The newest third_party/<prefix>-<version>/<file> of a development checkout.
QString inCheckout(const QString& prefix, const QString& file) {
    QDir dir(QCoreApplication::applicationDirPath());
    for (int up = 0; up < 5; ++up) {
        const QDir third(dir.filePath(QStringLiteral("third_party")));
        if (third.exists()) {
            QStringList found = third.entryList({prefix + QStringLiteral("-*")}, QDir::Dirs, QDir::Name);
            std::sort(found.begin(), found.end(), [&](const QString& a, const QString& b) {
                return QVersionNumber::fromString(a.mid(prefix.size() + 1)) > QVersionNumber::fromString(b.mid(prefix.size() + 1));
            });
            for (const QString& f : found) {
                const QFileInfo fi(third.filePath(f + QLatin1Char('/') + file));
                if (fi.isFile()) return fi.absoluteFilePath();
            }
        }
        if (!dir.cdUp()) break;
    }
    return {};
}
} // namespace

struct NoteModel::Api {
    const OrtApi* api = nullptr;
};

NoteModel::NoteModel() = default;
NoteModel::~NoteModel() { release(); }

bool NoteModel::locate(QString* runtimePath, QString* modelPath, QString* why) {
    const QString app = QCoreApplication::applicationDirPath();
    auto file = [](const QString& p) { const QFileInfo fi(p); return fi.isFile() ? fi.absoluteFilePath() : QString(); };
    QString rt = file(app + QStringLiteral("/audio-reader/onnxruntime.dll"));
    QString model = file(app + QStringLiteral("/audio-reader/basic-pitch.onnx"));
    if (rt.isEmpty()) rt = inCheckout(QStringLiteral("onnxruntime"), QStringLiteral("onnxruntime.dll"));
    if (model.isEmpty()) model = inCheckout(QStringLiteral("basic-pitch"), QStringLiteral("nmp.onnx"));
    if (rt.isEmpty() || model.isEmpty()) {
        if (why)
            *why = QStringLiteral("Audio Reader's note model isn't installed. It ships in the “audio-reader” folder beside shhh.exe: "
                                  "keep that folder with shhh, or reinstall shhh from its release zip.");
        return false;
    }
    if (runtimePath) *runtimePath = rt;
    if (modelPath) *modelPath = model;
    return true;
}

QString NoteModel::engineName() {
    QMutexLocker lock(&runtimeLock());
    const QString version = runtime().version;
    return version.isEmpty() ? QStringLiteral("Basic Pitch · ONNX Runtime") : QStringLiteral("Basic Pitch · ONNX Runtime %1").arg(version);
}

bool NoteModel::missingVcRuntime() {
    QMutexLocker lock(&runtimeLock());
    return runtime().vcMissing;
}

bool NoteModel::load(QString* error) {
    if (m_session) return true;
    QString rt, modelPath, why;
    if (!locate(&rt, &modelPath, &why)) { *error = why; return false; }
    const OrtApi* api = loadRuntime(rt, error);
    if (!api) return false;
    QFile f(modelPath);
    if (!f.open(QIODevice::ReadOnly)) { *error = QStringLiteral("The note model (%1) couldn't be opened").arg(QFileInfo(modelPath).fileName()); return false; }
    const QByteArray bytes = f.readAll();

    auto failed = [&](OrtStatus* status, const QString& what) {
        if (!status) return false;
        *error = QStringLiteral("%1: %2").arg(what, QString::fromUtf8(api->GetErrorMessage(status)));
        api->ReleaseStatus(status);
        return true;
    };
    OrtEnv* env = nullptr;
    if (failed(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "shhh", &env), QStringLiteral("The note runtime couldn't start"))) return false;
    if (OrtStatus* st = api->DisableTelemetryEvents(env)) api->ReleaseStatus(st);   // nothing is sent anywhere
    OrtSessionOptions* options = nullptr;
    if (failed(api->CreateSessionOptions(&options), QStringLiteral("The note runtime couldn't start"))) { api->ReleaseEnv(env); return false; }
    // Every core but one (shhh's window keeps one), and the graph optimized for them.
    const int threads = std::max(1, QThread::idealThreadCount() - 1);
    OrtStatus* st = api->SetIntraOpNumThreads(options, threads);
    if (!st) st = api->SetInterOpNumThreads(options, 1);
    if (!st) st = api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL);
    if (st) api->ReleaseStatus(st);
    OrtSession* session = nullptr;
    const bool bad = failed(api->CreateSessionFromArray(env, bytes.constData(), size_t(bytes.size()), options, &session),
                            QStringLiteral("The note model couldn't be read"));
    api->ReleaseSessionOptions(options);
    if (bad) { api->ReleaseEnv(env); return false; }
    // The model is the one expected: one input, its outputs by name.
    OrtAllocator* allocator = nullptr;
    size_t inputs = 0, outputs = 0;
    bool fits = !api->GetAllocatorWithDefaultOptions(&allocator) && !api->SessionGetInputCount(session, &inputs)
                && !api->SessionGetOutputCount(session, &outputs) && inputs == 1 && outputs >= 2;
    if (fits) {
        QStringList names;
        for (size_t i = 0; i < outputs; ++i) {
            char* name = nullptr;
            if (OrtStatus* s2 = api->SessionGetOutputName(session, i, allocator, &name)) { api->ReleaseStatus(s2); continue; }
            names << QString::fromUtf8(name);
            api->AllocatorFree(allocator, name);
        }
        char* in = nullptr;
        if (OrtStatus* s2 = api->SessionGetInputName(session, 0, allocator, &in)) { api->ReleaseStatus(s2); fits = false; }
        else { fits = QString::fromUtf8(in) == QLatin1String(kInput); api->AllocatorFree(allocator, in); }
        fits = fits && names.contains(QLatin1String(kNoteOutput)) && names.contains(QLatin1String(kOnsetOutput));
    }
    if (!fits) {
        api->ReleaseSession(session);
        api->ReleaseEnv(env);
        *error = QStringLiteral("The note model isn't the one shhh expects (Basic Pitch). Reinstall shhh from its release zip.");
        return false;
    }
    OrtMemoryInfo* memory = nullptr;
    if (failed(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory), QStringLiteral("The note runtime couldn't start"))) {
        api->ReleaseSession(session);
        api->ReleaseEnv(env);
        return false;
    }
    m_api = new Api{api};
    m_env = env;
    m_session = session;
    m_memory = memory;
    return true;
}

bool NoteModel::run(const float* windows, int count, float* note, float* onset, QString* error) {
    if (!m_session || count <= 0) { *error = QStringLiteral("The note model isn't loaded"); return false; }
    const OrtApi* api = m_api->api;
    auto failed = [&](OrtStatus* status) {
        if (!status) return false;
        *error = QStringLiteral("The note model stopped: %1").arg(QString::fromUtf8(api->GetErrorMessage(status)));
        api->ReleaseStatus(status);
        return true;
    };
    const int64_t shape[3] = {count, kWindow, 1};
    OrtValue* input = nullptr;
    if (failed(api->CreateTensorWithDataAsOrtValue(static_cast<const OrtMemoryInfo*>(m_memory), const_cast<float*>(windows),
                                                   size_t(count) * kWindow * sizeof(float), shape, 3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input)))
        return false;
    const char* inputNames[] = {kInput};
    const char* outputNames[] = {kNoteOutput, kOnsetOutput};
    OrtValue* outputs[2] = {nullptr, nullptr};
    const bool bad = failed(api->Run(static_cast<OrtSession*>(m_session), nullptr, inputNames, &input, 1, outputNames, 2, outputs));
    api->ReleaseValue(input);
    if (bad) return false;
    bool ok = true;
    float* targets[2] = {note, onset};
    for (int i = 0; i < 2 && ok; ++i) {
        OrtTensorTypeAndShapeInfo* info = nullptr;
        size_t dims = 0;
        int64_t d[3] = {0, 0, 0};
        ok = !failed(api->GetTensorTypeAndShape(outputs[i], &info));
        if (ok) {
            ok = !failed(api->GetDimensionsCount(info, &dims)) && dims == 3 && !failed(api->GetDimensions(info, d, 3))
                 && d[0] == count && d[1] == kFrames && d[2] == kKeys;
            api->ReleaseTensorTypeAndShapeInfo(info);
        }
        float* data = nullptr;
        if (ok) ok = !failed(api->GetTensorMutableData(outputs[i], reinterpret_cast<void**>(&data))) && data;
        if (ok) std::memcpy(targets[i], data, size_t(count) * kFrames * kKeys * sizeof(float));
        else if (error->isEmpty()) *error = QStringLiteral("The note model gave something unexpected back");
    }
    for (OrtValue* v : outputs) if (v) api->ReleaseValue(v);
    return ok;
}

void NoteModel::release() {
    if (!m_api) return;
    const OrtApi* api = m_api->api;
    if (m_memory) api->ReleaseMemoryInfo(static_cast<OrtMemoryInfo*>(m_memory));
    if (m_session) api->ReleaseSession(static_cast<OrtSession*>(m_session));
    if (m_env) api->ReleaseEnv(static_cast<OrtEnv*>(m_env));
    m_memory = m_session = m_env = nullptr;
    delete m_api;
    m_api = nullptr;
}

} // namespace Audio
