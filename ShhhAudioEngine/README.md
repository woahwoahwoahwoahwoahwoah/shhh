# ShhhAudioEngine

ShhhAudioEngine transcribes piano recordings to standard MIDI in C++17. It predicts key presses, releases, velocities, sustain (CC64), and soft pedal (CC67). The included transformer was trained on key releases without extending notes under sustain.

## Run on Windows

Open PowerShell in the directory containing `ShhhAudioEngine.exe`. Keep the supplied DLLs and `pretrained` folder beside the executable. No Python environment is required.

```powershell
.\ShhhAudioEngine.exe "C:\Music\performance.wav" "C:\Music\performance.mid"
.\ShhhAudioEngine.exe --help
```

Input can be WAV, MP3, or FLAC. The decoder converts the sample rate to the model rate, normally 44.1 kHz. Pass a different output filename if you want to keep an existing MIDI. This is an offline command-line application.

| Option | Behavior |
| --- | --- |
| `--conf FILE` and `--weight FILE` | Use a matched JSON model configuration and float32 Safetensors weights. |
| `--device cpu` | Default for the Windows package. A CUDA-enabled LibTorch build can also use `cuda` or `cuda:0`. |
| `--segmentSize 16 --segmentHopSize 8` | Window duration and advance, in seconds. Keep the advance at or below the duration. Shorter segments reduce memory use and can change predictions. |
| `--threads 2` | Limit CPU tensor computation threads. |
| `--reference` | Use the dense FP32 scoring and padding path for comparison. |
| `--velocity hamming` | Use the most likely velocity. Other choices are `mse` (mean), `mae` (median), and `match` (maximum probability within the velocity tolerance). |

The default model uses learned Gaussian windows, a Hann window, a mel filter bank, and alternating frequency and time attention. The semi-Markov CRF chooses non-overlapping intervals for each of 90 symbols. Prediction heads refine onset and release timing. Overlapping segments share decoding boundaries and incomplete events.

## Inference performance and precision

The transformer keeps the checkpoint, attention, interval scores and timing heads in FP32. The input cache uses signed 16-bit fixed-point storage only if multiplying each sample by 32768 gives an integer in range and converting it back reproduces the original value. Otherwise it keeps the recording in FP32. This saves half the sample storage for eligible recordings. It does not quantize neural weights or make arbitrary floating-point audio less precise.

The optimized path keeps a reusable segment buffer, the learned analysis windows and the positional embeddings for one recording. It processes every segment that contains actual input, including partial final segments. It skips windows composed entirely of trailing padding. With custom checkpoints that emit events on pure padding, use `--reference` to reproduce that behavior.

On CPU the inner-product decoder processes six symbols at a time, reusing a score buffer. It dispatches to an AVX2 implementation when the processor and OS support it and otherwise uses scalar FP32 arithmetic. To build without the AVX2 kernel, set `-DSHHH_ENABLE_AVX2=OFF`. Training, the GRU model and the general CRF retain dense scores. The Windows package uses the CPU. CUDA requires a separate CUDA-enabled LibTorch build.

To compare the two paths on Windows, run the following from the package folder. The script reports elapsed time and sampled peak working set, and checks the SHA-256 hashes of the MIDI files. Each run writes into a new temporary folder. Short recordings benefit more from skipping empty padding than long recordings.

```powershell
.\tools\CompareInference.ps1 -Audio .\tests\chord.wav -Threads 2
```

## Build from source

Use CMake 3.21 or later and the C++17 LibTorch SDK. The Windows commands use a Visual Studio x64 Developer PowerShell with Ninja. Use the Release configuration with the release SDK.

```powershell
cmake -P tools/FetchLibTorch.cmake
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix out/ShhhAudioEngine
```

The first command downloads the Windows x64 CPU build of LibTorch 2.6.0 and checks its SHA-256. To use your own SDK, omit that command and add `-DCMAKE_PREFIX_PATH="path/to/libtorch"` to the configure command. Use a fresh build folder for a different SDK. On Linux the SDK's shared libraries must also be on the runtime loader path. Windows x64 CPU is the tested build.

Run `build/ShhhAudioEngine.exe crf` for a semi-CRF example. The public C++ headers are in `include/ShhhAudioEngine`. Link the CMake target `ShhhAudio` when embedding the engine. The library API accepts explicit paths for the model and weights.

```cpp
#include <ShhhAudioEngine/Engine.h>

int main() {
    ShhhAudioEngine::TranscriptionOptions options;
    options.config = "pretrained/2.0.conf";
    options.weights = "pretrained/2.0.safetensors";
    auto notes = ShhhAudioEngine::transcribe("performance.wav", options);
    ShhhAudioEngine::writeMidi("performance.mid", notes);
}
```

`ShhhAudioEngine::Transcriber` does the same for sound that arrives piece by piece, holding only one segment in memory. Feed interleaved frames at `sampleRate()` to `add()`, then call `finish()`. Its notes are those `transcribe()` returns, and each also has `presence` and `attack`: how sure the network is, from 0 to 1, that the key sounds and that it is struck.

## Prepare MAESTRO and train

The dataset command reads a MAESTRO metadata CSV and the referenced MIDI files. It writes `train.jsonl`, `val.jsonl`, and `test.jsonl`. Each record keeps the original metadata and an array of events in the order start seconds, end seconds, MIDI pitch or negative controller number, velocity. Audio stays in the dataset directory. Omit `--noPedalExtension` to sustain notes until pedal release or a repeated key press.

```powershell
.\ShhhAudioEngine.exe dataset D:\MAESTRO D:\MAESTRO\maestro-v3.0.0.csv metadata --noPedalExtension
.\ShhhAudioEngine.exe train runs\piano.safetensors --datasetPath D:\MAESTRO --datasetMetaFile_train metadata\train.jsonl --datasetMetaFile_val metadata\val.jsonl --modelConf pretrained\2.0.conf --weight pretrained\2.0.safetensors --batchSize 1 --nIter 1000 --saveEvery 100
```

- Supply `--weight` to fine-tune, or omit it for random initialization. The alternative `pretrained/ablation.conf` selects the convolutional bidirectional GRU model with a pairwise interval scorer. Its weights must be trained separately.
- To resume, keep the checkpoint and its `.optim.safetensors` companion together and increase `--nIter` to the desired total. The optimizer uses rectified AdaBelief, a one-cycle learning rate, and quantile gradient clipping. With validation data the lowest loss checkpoint is saved separately with suffix `.best.safetensors`.
- The trainer writes CSV and TensorBoard scalar events beside the checkpoint. Validation includes negative log likelihood per second, precision, recall, note F1, exact interval F1, frame F1, and forced velocity and endpoint errors.
- Use `--augment` for random channel mixing, pitch shifts, equalization, and Gaussian noise. Optional `--irFolder` and `--noiseFolder` accept WAV directories. The DSP and resampling implementations differ from the Python libraries, so augmented samples can differ.
- Training uses one process. `--dataLoaderWorkers` controls parallel audio loading. `--nProcess N` multiplies the logical batch size by N. With CUDA the transformer splits this batch across N local devices. CPU training and the recurrent model process the full batch on one device, keeping normalization statistics shared. The former networked process launcher is not included.
- Full-size training and validation require substantial memory. Try `--batchSize 1 --chunkSize 2 --hopSize 1` for a shorter trial. The optimizer resumes its moment estimates, step and clipping history. Shuffling and augmentation restart with a new seed derived from the step.

## Evaluate and plot

```powershell
.\ShhhAudioEngine.exe eval estimated reference --outputJSON results.json --noPedalExtension --nProcess 2
.\ShhhAudioEngine.exe plot results.json --output deviations.svg --cumulative --absolute --T 50
```

Evaluation accepts two MIDI files or two directory trees paired by relative path. It reports precision, recall, F1, and overlap for note and pedal activity, with timing and velocity criteria. The default onset tolerance is 50 ms. Offset matching allows the larger of 50 ms and 20% of the reference duration. Use `--alignOnset` for median timing correction. By default the evaluator extends reference notes under sustain. For unextended labels, supply `--noPedalExtension`.

Reports contain `aggregated` metrics and `detailed` per-file metrics. Each deviation is the pitch followed by reference minus estimated onset and offset, in seconds. The plot command writes SVG density or cumulative curves. Use `--offset` for releases, `--targetPitch 60` for middle C, or pass multiple reports and `--labels` for comparisons.

## Compatibility and tests

The original PyTorch checkpoint was converted once to Safetensors. All 184 tensors were compared element by element with the source state dictionary. The C++ loader accepts float32 Safetensors. Legacy pickle checkpoints and dataset indexes must be converted or regenerated. The CLI uses subcommands in place of separate scripts.

The CTest suite checks the CRF partition and gradients, forced decoding, tempo changes, running status, pedal handling, resampling, evaluation, SVG output, transcription, dataset creation, and small training and resume runs for both models. The included `tests/chord.wav` is a synthetic four-note signal. The short-window regression uses a 2-second window and 1-second advance. For the full default-window comparison, run the following in PowerShell.

```powershell
$env:SHHH_TEST_FULL = "1"
ctest --test-dir build -C Release --output-on-failure
```

## Credits and license

C++ port of Transkun by Yujia Yan, distributed under the [MIT license](LICENSE). The supplied model and architecture originate from the accompanying research on [event-based piano transcription](https://openreview.net/forum?id=DGA8XbJ8FVd) and [non-hierarchical transformers for piano transcription](https://arxiv.org/abs/2404.09466). The original copyright notice is preserved. Third-party notices for LibTorch, miniaudio, and nlohmann/json are in `third_party`.
