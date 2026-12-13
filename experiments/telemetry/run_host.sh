#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
check() {
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined       -fno-sanitize-recover=all -I../../src "$@" -lm
}
check room_buderus.c test_room_buderus.c -o "$tmp/buderus"
"$tmp/buderus"
check room_buderus.c room_wire.c ../../src/room_cloud_queue.c test_room_wire.c -o "$tmp/wire"
"$tmp/wire" | node --input-type=module -e '
  import {projection} from "./receiver.mjs";
  import {readFileSync} from "node:fs";
  import assert from "node:assert/strict";
  const x=JSON.parse(readFileSync(0,"utf8"));
  assert.deepEqual(projection(x),x);
  assert.equal(x.indoor.temperature_mdeg,20012);
  assert.equal(x.boiler.flow_mdeg,42100);
  assert.equal(x.boiler.return_mdeg,null);
  console.log("ROOM_CLOUD_WIRE_PASS C snapshot to Worker canonical projection");
'
node --test receiver.test.mjs
