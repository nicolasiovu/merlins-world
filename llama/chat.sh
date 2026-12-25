#!/bin/bash

curl -s http://127.0.0.1:8080/v1/chat/completions \
  -H 'Content-Type: application/json' \
  -d '{
    "messages": [
      {"role": "system", "content": "You are a concise assistant."},
      {"role": "user", "content": "Say hi in five words."}
    ],
    "max_tokens": 64,
    "temperature": 0.7
  }'
