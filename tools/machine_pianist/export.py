import json, struct, sys
from pathlib import Path

import h5py
import joblib
import numpy as np


def tensors(h5):
    weights = h5["model_weights"]
    config = h5.attrs["model_config"]
    config = json.loads(config if isinstance(config, str) else config.decode())
    gru, dense, norm = 0, 0, 0
    for layer in config["config"]["layers"]:
        kind, name = layer["class_name"], layer["config"]["name"]
        found = {}
        if name in weights:
            weights[name].visititems(lambda n, o: found.__setitem__(n, np.asarray(o, dtype="<f4")) if isinstance(o, h5py.Dataset) else None)
        if kind == "Bidirectional":
            cell = layer["config"]["layer"]["config"]
            assert cell["reset_after"] and cell["activation"] == "tanh" and cell["recurrent_activation"] == "sigmoid"
            for way in ("forward", "backward"):
                for part in ("kernel", "recurrent_kernel", "bias"):
                    yield "gru%d.%s.%s" % (gru, way, part), next(v for k, v in found.items() if "/%s_gru" % way in k and k.endswith("/%s:0" % part))
            gru += 1
        elif kind == "BatchNormalization":
            assert abs(layer["config"]["epsilon"] - 0.001) < 1e-9
            for part in ("gamma", "beta", "moving_mean", "moving_variance"):
                yield "norm%d.%s" % (norm, part), next(v for k, v in found.items() if k.endswith("/%s:0" % part))
            norm += 1
        elif kind == "Dense":
            for part in ("kernel", "bias"):
                yield "dense%d.%s" % (dense, part), next(v for k, v in found.items() if k.endswith("/%s:0" % part))
            dense += 1


def export(source, number, target):
    folder = source / "production_models" / ("model%s" % number)
    parts = {}
    with h5py.File(folder / "machine_pianist.h5", "r") as h5:
        parts.update(tensors(h5))
    for side in ("X", "Y"):
        scaler = joblib.load(folder / ("model%s_scaler_%s.bin" % (number, side)))
        parts["scale%s.mean" % side] = np.asarray(scaler.mean_, dtype="<f4")
        parts["scale%s.scale" % side] = np.asarray(scaler.scale_, dtype="<f4")
    with open(target / ("pianist-%s.bin" % number), "wb") as out:
        out.write(b"SHHHPNO1" + struct.pack("<I", len(parts)))
        for name, values in parts.items():
            out.write(struct.pack("<B", len(name)) + name.encode() + struct.pack("<B", values.ndim) + struct.pack("<%dI" % values.ndim, *values.shape))
            out.write(values.astype("<f4").tobytes())
    print("model", number, len(parts), "tensors", sum(v.size for v in parts.values()), "numbers")


if __name__ == "__main__":
    for number in sys.argv[3:]:
        export(Path(sys.argv[1]), number, Path(sys.argv[2]))
