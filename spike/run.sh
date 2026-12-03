#!/bin/sh
set -e
cd "$(dirname "$0")/.."
java -jar tools/jasmin.jar -d spike/out spike/Hello.j
java -cp spike/out Hello
