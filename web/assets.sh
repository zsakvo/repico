#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
web/node_modules/.bin/esbuild web/worker.js --bundle --format=esm --external:./repico.mjs --loader:.txt=text --outfile=build/web/worker.js
cp web/index.html web/style.css web/app.js build/web/
