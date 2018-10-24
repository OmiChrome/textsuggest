#!/usr/bin/env bash

build=true

case "$1" in
	"--skip-build")
		echo "Skipping build..."
		build=false
	;;
esac

if $("$build"); then
	sh build.sh --static
fi

projectroot=$(pwd)
builddir=/tmp/TextSuggest-bin-pkg-build


mkdir -p $builddir
cp bin/* $builddir/

cd $builddir

cd $projectroot

cp -r textsuggest $builddir/textsuggest-data
rm -r $builddir/textsuggest-data/processors/*.cpp
cp README.md $builddir
cp LICENSE $builddir
cp bin-pkg-tools/install-bin-pkg.sh $builddir/install.sh

cd $builddir

zip -r TextSuggest-Pkg.zip * **/*

echo "TextSuggest-Pkg.zip at $builddir/TextSuggest-Pkg.zip"

cd $projectroot