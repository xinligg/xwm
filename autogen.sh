#!/bin/sh
autopoint -f
aclocal
automake -ac
autoconf -f
touch config.rpath
