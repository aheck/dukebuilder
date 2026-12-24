#!/bin/bash

cd "$(dirname "$0")" || exit 1
exec meson test -C build -v "$@"
