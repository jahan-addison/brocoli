#!/usr/bin/env bash
#####################################################################################
## Copyright (c) Jahan Addison
##
## This software is dual-licensed under the Apache License, Version 2.0
## or the GNU General Public License, Version 3.0 or later.
## You may choose either license at your option.
##
## See the LICENSE.Apache-v2 and LICENSE.GPL-v3 files in the project root
## for the full text of these licenses.
#####################################################################################

# Each stage of the compiler on one Brocoli source file, in order: the AST,
# the HIR after semantic analysis, the ITA, and the assembly of each target.
#
#   ast      the parse tree, as a tree
#   hir      each expression's HIR, as a tree
#   ir       the ITA quadruples of each function
#   arm64    the ARM64 assembly
#   x86_64   the x86-64 assembly

usage() {
    cat <<USAGE
Usage: $(basename "$0") [-d <directory>] [-s <stage>] <file.b>

Print each stage of the compiler on a Brocoli source file, from the AST to
the assembly of each target.

Options:
  -d <directory>  Root of the credence source, default .
  -s <stage>      Print one stage: ast, hir, ir, arm64, or x86_64
  -h, --help      Show this help message

Examples:
  $(basename "$0") examples/walkthrough.b
  $(basename "$0") -s ir examples/walkthrough.b
USAGE
}

DIRECTORY='.'
STAGES=(ast hir ir arm64 x86_64)
SOURCE=''

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        -d) DIRECTORY="$2"; shift 2 ;;
        -s) STAGES=("$2"); shift 2 ;;
        -*) usage >&2; exit 1 ;;
        *)
            if [[ -n "$SOURCE" ]]; then
                usage >&2
                exit 1
            fi
            SOURCE="$1"; shift ;;
    esac
done

if [[ -z "$SOURCE" ]]; then
    usage >&2
    exit 1
fi

for stage in "${STAGES[@]}"; do
    case "$stage" in
        ast|hir|ir|arm64|x86_64) ;;
        *) usage >&2; exit 1 ;;
    esac
done

CREDENCE_BINARY="$DIRECTORY/build/credence"

if [[ ! -x "$CREDENCE_BINARY" ]]; then
    echo "$CREDENCE_BINARY is not built, see development.md" >&2
    exit 1
fi

# the ast and hir targets print a tree with -p
for stage in "${STAGES[@]}"; do
    echo "## $stage"
    echo
    case "$stage" in
        ast|hir) "$CREDENCE_BINARY" -t "$stage" -p "$SOURCE" ;;
        *) "$CREDENCE_BINARY" -t "$stage" "$SOURCE" ;;
    esac
    echo
done
