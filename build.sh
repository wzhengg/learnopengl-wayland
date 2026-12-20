#!/bin/sh

set -xe

XDG_SHELL=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
wayland-scanner --strict client-header $XDG_SHELL xdg-shell.h
wayland-scanner --strict private-code  $XDG_SHELL xdg-shell.c

gcc -c xdg-shell.c -o xdg-shell.o

FLAGS="-Wall -Wextra -std=c++11 -O0 -ggdb -Wno-unused-parameter"
LIBS="-lwayland-client -lwayland-egl -lEGL -lxkbcommon"
g++ $FLAGS $LIBS -Iincludes -o main main.cpp xdg-shell.o
