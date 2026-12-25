# merlins-world
A 24/7 autonomous world for continuous, persistent memory/personality LLM driven characters. Inspired by pinos.world

## Basic setup

Requirements: CMake, Ninja, g++ (C++20), libcurl and nlohmann-json headers, GoogleTest. On WSL2 with an NVIDIA GPU, also install the Linux CUDA toolkit inside WSL (`cuda-toolkit-13-0`). The Windows toolkit is not usable from WSL.

Clone and fetch llama.cpp (a submodule pinned to a known commit):

```bash
git clone <this-repo-url> merlins-world
cd merlins-world
git submodule update --init
```

Build llama-server and start it with a model from `llama/models/`:

```bash
cd llama
./compile.sh
./startup.sh                  # 127.0.0.1:8080; MODEL=... to pick another .gguf
./chat.sh                     # quick test reply
./shutdown.sh
```

Build and test the orchestration engine:

```bash
cd ../orchestration-engine
cmake -B build -G Ninja
cmake --build build
./build/orch_tests            # the live-server test is skipped if llama-server is down
./build/orch_app              # sends one chat message and prints the reply
```

Models are not in the repo. Download a GGUF into `llama/models/`, for example `Qwen3-4B-Q4_K_M.gguf` from the `Qwen/Qwen3-4B-GGUF` Hugging Face repo.
