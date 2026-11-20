#!/bin/bash
which glxinfo || DEBIAN_FRONTEND=noninteractive apt-get install -y mesa-utils x11-utils >/dev/null 2>&1
Xvfb :42 -screen 0 1280x720x24 -nolisten tcp +extension GLX > /tmp/xvfb.log 2>&1 & XV=$!; sleep 2
DISPLAY=:42 xdpyinfo 2>/dev/null | grep -i glx | head -3
DISPLAY=:42 glxinfo -B 2>&1 | head -8
kill $XV
