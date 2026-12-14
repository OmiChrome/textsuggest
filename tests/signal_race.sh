#!/usr/bin/env bash
# A SIGTERM taken by another thread while the child is being registered must still
# stop the child: TextSuggest dies of SIGTERM and the child never runs to the end.
set -u
bin=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
marker=$dir/late

"$bin" "$marker"
status=$?
if [ "$status" -ne 143 ]; then
    echo "FAIL: expected death by SIGTERM (143), got $status"
    exit 1
fi
sleep 2  # the child would have touched the marker after 1 s
if [ -e "$marker" ]; then
    echo "FAIL: the child outlived TextSuggest"
    exit 1
fi
echo "PASS: signal during child registration stops the child"
