#!/bin/sh

set -xe

XDG_SHELL=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
wayland-scanner --strict client-header $XDG_SHELL xdg-shell.h
wayland-scanner --strict private-code  $XDG_SHELL xdg-shell.c

POINTER_CONSTRAINTS=/usr/share/wayland-protocols/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml
wayland-scanner --strict client-header $POINTER_CONSTRAINTS pointer-constraints.h
wayland-scanner --strict private-code  $POINTER_CONSTRAINTS pointer-constraints.c

RELATIVE_POINTER=/usr/share/wayland-protocols/unstable/relative-pointer/relative-pointer-unstable-v1.xml
wayland-scanner --strict client-header $RELATIVE_POINTER relative-pointer.h
wayland-scanner --strict private-code  $RELATIVE_POINTER relative-pointer.c

gcc -c xdg-shell.c           -o xdg-shell.o
gcc -c pointer-constraints.c -o pointer-constraints.o
gcc -c relative-pointer.c    -o relative-pointer.o

FLAGS="-Iincludes -Wall -Wextra -std=c++11 -O0 -ggdb -Wno-unused-parameter"
LIBS="-lwayland-client -lwayland-egl -lEGL -lxkbcommon"
g++ $FLAGS $LIBS -o main main.cpp xdg-shell.o pointer-constraints.o relative-pointer.o
