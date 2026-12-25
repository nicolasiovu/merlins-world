#!/bin/bash
# Start llama-server with a local Qwen model.
#
# Usage:
#   ./startup.sh                          # default model (Qwen3-4B Q4_K_M)
#   MODEL=qwen2.5-3b-instruct-q5_k_m.gguf ./startup.sh
#   PORT=9000 CTX=4096 ./startup.sh
#
# Models live in llama/models/. Override any setting with an env var below.
set -euo pipefail
cd "$(dirname "$0")"

MODEL="${MODEL:-Qwen3-4B-Q4_K_M.gguf}"
HOST="${HOST:-127.0.0.1}"
PORT="${PORT:-8080}"
CTX="${CTX:-8192}"          # total context across all slots
PARALLEL="${PARALLEL:-2}"   # concurrent slots; each gets CTX / PARALLEL
NGL="${NGL:-99}"            # layers on GPU; lower if you run out of VRAM
REASONING="${REASONING:-off}"  # Qwen3 thinking mode; off keeps replies short and fast

MODEL_PATH="models/${MODEL}"
SERVER="build/bin/llama-server"

if [ ! -x "$SERVER" ]; then
    echo "error: $SERVER not found. Run ./compile.sh first." >&2
    exit 1
fi
if [ ! -f "$MODEL_PATH" ]; then
    echo "error: model not found: $MODEL_PATH" >&2
    echo "Available:" >&2
    ls models/*.gguf 2>/dev/null | grep -v ggml-vocab | sed 's|^|  |' >&2
    exit 1
fi

echo "Starting llama-server"
echo "  model:    $MODEL_PATH"
echo "  endpoint: http://${HOST}:${PORT}  (POST /v1/chat/completions, GET /health)"
echo "  context:  ${CTX} total, ${PARALLEL} slots, GPU layers: ${NGL}, reasoning: ${REASONING}"

# exec replaces this shell so Ctrl-C goes straight to the server.
exec "$SERVER" \
    -m "$MODEL_PATH" \
    -c "$CTX" \
    -np "$PARALLEL" \
    -ngl "$NGL" \
    -fa on \
    --jinja \
    --reasoning "$REASONING" \
    --host "$HOST" \
    --port "$PORT"
