# Source this before running the tracer: local Node + Chromium libs (no sudo install needed).
export PATH="$HOME/ps4/tools/node/bin:$PATH"
L="$HOME/ps4/tools/chromium-libs/usr/lib/x86_64-linux-gnu"
export LD_LIBRARY_PATH="$L:$L/nss${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
