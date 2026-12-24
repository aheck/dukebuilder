#!/bin/bash

exec "$(dirname "$0")/run-tests.sh" --suite integration "$@"
