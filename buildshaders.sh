(set -o igncr) 2>/dev/null && set -o igncr; # comment is needed on Windows to ignore this lines trailing \r

if [ "$(uname)" = "Linux" ]; then
	# There is no Linux ShaderCompiler in the repo yet: the checked-in
	# extensionless Rendering/ShaderCompiler/ShaderCompiler is the macOS
	# build used by the Darwin path below, and building the compiler
	# from source on Linux is Phase 42 (see PHASES.md). This script used
	# to exit 0 here, silently pretending the shader packs had been
	# regenerated while the build reused the shipped shaders/*.pack
	# files, whose Mesa compatibility is unverified. Fail loudly
	# instead, unless a real Linux compiler is available: either built
	# in place at Rendering/ShaderCompiler/ShaderCompiler, or pointed
	# to by the SHADERCOMPILER environment variable.
	FOLDER=$(dirname "$0")
	COMPILER=${SHADERCOMPILER:-"$FOLDER/Rendering/ShaderCompiler/ShaderCompiler"}

	# An explicitly set SHADERCOMPILER is the caller's assertion that
	# the path is a Linux compiler, so it is run as-is below. For the
	# default in-tree path, only run a binary that is actually a Linux
	# ELF; never try to execute the macOS binary and never fake success.
	MAGIC=$(head -c 4 "$COMPILER" 2>/dev/null | od -An -tx1 | tr -d ' \n')
	if [ -z "$SHADERCOMPILER" ] && [ "$MAGIC" != "7f454c46" ]; then
		echo "buildshaders.sh: no Linux ShaderCompiler available at $COMPILER" >&2
		echo "buildshaders.sh: shader packs were NOT regenerated; the shipped shaders/*.pack files are precompiled and unverified on Mesa (Phase 42)." >&2
		echo "buildshaders.sh: build Rendering/ShaderCompiler from source for Linux, then re-run with SHADERCOMPILER=/path/to/ShaderCompiler." >&2
		exit 1
	fi

	exec "$COMPILER" /P "$FOLDER/shaders" glsl glsl3 glsles glsles3
elif [ "$(uname)" != "Darwin" ]; then
	# Windows has a number of compatibility layers with different uname results.
	EXE=.exe
fi

FOLDER=$(dirname "$0")
"$FOLDER/Rendering/ShaderCompiler/ShaderCompiler$EXE" /P "$FOLDER/shaders" glsl glsl3 glsles glsles3
