#!/usr/bin/env python3
"""Replay pinned upstream selectors with a synthetic clock; no hardware/network."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

upstream = Path(sys.argv[1])
refs = (
    "7593c784f2c85ef012916c83326b2992527cf3fa", # v0.8 head
    "ac0af49b918fd7ddd47b15815f2220710e2ba1b0", # early v0.8.5 snapshot
    "b498d6b0a06745688f40627c08e1548d0ee32cee", # v0.8.5 head
)

def read(ref, name):
    return subprocess.check_output(
        ["git", "-C", upstream, "show", f"{ref}:src/{name}"], text=True)

def section(text, start, end):
    return text[text.index(start):text.index(end, text.index(start))]

code = """
#include <cassert>
#include <cstdio>
static unsigned long clock_ms=1000;
unsigned long millis() { return clock_ms; }
""" + "FILTER_AND_MEAN" + """
constexpr int MAX_PID_SRC=4;
struct SD_Termo {
    x_mean t_mean[8];
    struct { int t_interval=1, xChanged=0; unsigned long xChanged_t=0; void NextTact(){} void Init_I(float){} } mypid;
    int srcTroom=3, srcText=4, IsSetTemp=0, InTstartset=0;
    float tempindoor=0, tempoutdoor=0;
    void loop_mean();
    int loop_pid_gettemp(int &);
};
""" + "EXACT_LOOP_AND_SELECTOR" + """
int main() {
    SD_Termo c;
    int start=1;
    c.t_mean[0].add(19.0f); // healthy local room sensor already present
    c.loop_mean();
    assert(!(c.loop_pid_gettemp(start)&1));
    clock_ms=2000;
    c.t_mean[3].add(22.5f);
    c.t_mean[4].add(6.0f);
    c.loop_mean();
    assert(c.loop_pid_gettemp(start)==3 && c.tempindoor==22.5f && c.tempoutdoor==6.0f);
    for (auto lag : {31000ul, 601000ul, 86400000ul}) {
        clock_ms=2000+lag;
        c.t_mean[0].add(19.0f);
        c.loop_mean();
        assert(c.loop_pid_gettemp(start)==3 && c.tempindoor==22.5f && c.tempoutdoor==6.0f);
        assert(c.srcTroom==3 && c.t_mean[3].isset>=0 && c.t_mean[4].isset>=0);
        TIMESTAMP_IF_AVAILABLE
        std::printf("UPSTREAM_STALE_STILL_USED at %lu ms, indoor=%.1f, outdoor=%.1f\\n",
                    lag,c.tempindoor,c.tempoutdoor);
    }
    c.srcTroom=0; // explicit local selection, never an automatic fallback
    assert(c.loop_pid_gettemp(start)&1);
    assert(c.tempindoor==19.0f);
    std::puts("UPSTREAM_LOCAL_ONLY_ON_EXPLICIT_SELECTION");
}
"""
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/"test.cpp"
    exe=Path(d)/"test"
    for ref in refs:
        print("UPSTREAM_SOURCE",ref,flush=True)
        mean=section(read(ref,"SD_OpenTherm.hpp"),"class x_mean","class BoilerStatisic")
        selector=section(read(ref,"SD_pid_control.cpp"),"void SD_Termo::loop_mean","#endif // PID_USE")
        timed="t_set" in mean
        fixture=code.replace("FILTER_AND_MEAN",(read(ref,"SD_filter.hpp") if timed else "")+mean)
        fixture=fixture.replace("EXACT_LOOP_AND_SELECTOR",selector)
        fixture=fixture.replace("TIMESTAMP_IF_AVAILABLE",
            "assert(c.t_mean[3].t_set==2000 && c.t_mean[4].t_set==2000);" if timed else "")
        src.write_text("#include <initializer_list>\n"+fixture)
        subprocess.run([os.environ.get("CXX","c++"), "-std=c++17", "-Wall", "-Wextra",
                        "-fsanitize=undefined", "-fno-sanitize-recover=all", src, "-o", exe], check=True)
        subprocess.run([exe], check=True)
