#!/bin/sh
autopoint -f
aclocal
autoheader
automake -ac
autoconf -f
touch config.rpath
