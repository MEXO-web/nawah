#!/bin/sh
# The editor's command table and console, called directly: no device, no GL.
# javac is told the sources are UTF-8, because the labels are Arabic.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)

if [ -n "$JAVA_HOME" ] && [ -x "$JAVA_HOME/bin/javac" ]; then
    javac="$JAVA_HOME/bin/javac"
    java="$JAVA_HOME/bin/java"
elif command -v javac >/dev/null 2>&1; then
    javac=javac
    java=java
else
    echo "no JDK: set JAVA_HOME or put javac on PATH" >&2
    exit 1
fi

out=${TMPDIR:-/tmp}/nawah-java-tests
rm -rf "$out" && mkdir -p "$out"
"$javac" -encoding UTF-8 -d "$out" \
    "$root/app/src/main/java/com/nawah/engine/Commands.java" \
    "$root/app/src/main/java/com/nawah/engine/Console.java" \
    "$here/CommandsTest.java"
"$java" -cp "$out" com.nawah.engine.CommandsTest
