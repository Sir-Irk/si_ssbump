#!/bin/sh
# Tests the command line tool. Returns 0 if everything passes.
#
#     sh tests/tool.sh ./ssbump
#
# Makes small PGM and PPM height maps and compares the pixels with the same hand-worked values as test.c.
tool=$1
dir=$(mktemp -d) || exit 2
trap 'rm -rf "$dir"' EXIT
failures=0

fail()
{
    echo "  FAIL $1"
    failures=$((failures + 1))
}

# Pixel <index> of a TGA from the tool with <channels> channels, as "r g b" or "r g b a". Rows are stored bottom up.
pixel()
{
    od -An -v -tu1 -j $((18 + $2 * $3)) -N "$3" "$1" | awk '{ print $3, $2, $1 (NF > 3 ? " " $4 : "") }'
}

expect_pixel()
{
    actual=$(pixel "$1" "$2" "$3")
    [ "$actual" = "$4" ] || fail "$5: expected $4 but got $actual"
}

expect_error()
{
    what=$1
    shift
    if "$tool" "$@" > "$dir/log" 2>&1; then
        fail "$what should fail"
    elif [ ! -s "$dir/log" ]; then
        fail "$what should say why"
    fi
}

# Flat, 9x9
awk 'BEGIN { print "P5 9 9 255"; for (i = 0; i < 81; ++i) printf "d" }' > "$dir/flat.pgm"
"$tool" "$dir/flat.pgm" > "$dir/log" 2>&1 || fail "flat"
expect_pixel "$dir/flat-ssbump.tga" 40 3 "147 147 147" "flat"
[ "$(wc -c < "$dir/flat-ssbump.tga")" -eq $((18 + 81 * 3)) ] || fail "no alpha channel by default"
grep -q warning "$dir/log" || fail "flat heights give a warning"
"$tool" --ao --brightness 0.57735 "$dir/flat.pgm" > "$dir/log" 2>&1 || fail "flat with ambient occlusion"
expect_pixel "$dir/flat-ssbump.tga" 40 4 "85 85 85 255" "flat with ambient occlusion"

# Rises by 1 of 255 per pixel to the right, so a scale of 255 / 8 is a 45 degree slope. The bytes are letters
# that count up, because awk cannot print every byte in every locale.
awk 'BEGIN { print "P5 9 9 255"; for (i = 0; i < 81; ++i) printf "%s", substr("ABCDEFGHI", i % 9 + 1, 1) }' > "$dir/ramp.pgm"
"$tool" "$dir/ramp.pgm" -o "$dir/out.tga" --scale 31.875 --distance 2 > "$dir/log" 2>&1 || fail "ramp"
expect_pixel "$dir/out.tga" 40 3 "0 178 178" "ramp to the right"

# The same slope with 16 bits, rising by 1 of 65535 per pixel. In 8 bits it would be flat.
awk 'BEGIN { print "P5 9 9 65535"; for (i = 0; i < 81; ++i) printf "A%s", substr("ABCDEFGHI", i % 9 + 1, 1) }' > "$dir/deep.pgm"
"$tool" "$dir/deep.pgm" -o "$dir/out.tga" --scale 8191.875 --distance 2 > "$dir/log" 2>&1 || fail "16 bit ramp"
expect_pixel "$dir/out.tga" 40 3 "0 178 178" "16 bit ramp"

# Only red rises, so --heights red sees the ramp
awk 'BEGIN { print "P6 9 9 255"; for (i = 0; i < 81; ++i) printf "%szz", substr("ABCDEFGHI", i % 9 + 1, 1) }' > "$dir/red.ppm"
"$tool" "$dir/red.ppm" -o "$dir/out.tga" --scale 31.875 --distance 2 --heights red > "$dir/log" 2>&1 || fail "red heights"
expect_pixel "$dir/out.tga" 40 3 "0 178 178" "red heights"

# --valve takes the bumpscale, which is 8 times the scale, and later options still count
"$tool" "$dir/ramp.pgm" -o "$dir/out.tga" --valve 255 --heights luminance --shadow 0 > "$dir/log" 2>&1 || fail "--valve"
expect_pixel "$dir/out.tga" 40 3 "0 178 178" "--valve without shadows"
# In this mode a slope shadows itself a little
"$tool" "$dir/ramp.pgm" -o "$dir/out.tga" --valve 255 --heights luminance --distance 2 > "$dir/log" 2>&1 || fail "--valve"
[ "$(pixel "$dir/out.tga" 40 3)" != "0 178 178" ] || fail "--valve changes the shadows"
expect_error "--valve without alpha heights" "$dir/ramp.pgm" --valve 8

# A PNG can be read back, and several files at once each get their own output
"$tool" "$dir/ramp.pgm" -o "$dir/out.PNG" --ao --wrap --flip-y > "$dir/log" 2>&1 || fail "write a PNG"
"$tool" "$dir/out.PNG" "$dir/ramp.pgm" --heights luminance --blur 1.5 > "$dir/log" 2>&1 || fail "read the PNG"
[ -s "$dir/out-ssbump.tga" ] && [ -s "$dir/ramp-ssbump.tga" ] || fail "several files at once"
"$tool" "$dir/out.PNG" --heights alpha > "$dir/log" 2>&1 || fail "alpha heights"

"$tool" --help > "$dir/log" && [ -s "$dir/log" ] || fail "--help"
"$tool" --version > "$dir/log" && [ -s "$dir/log" ] || fail "--version"
expect_error "no height map"
expect_error "a missing file" "$dir/missing.png"
expect_error "a file that is not an image" "$0"
expect_error "one bad file of two" "$dir/missing.png" "$dir/ramp.pgm"
expect_error "alpha heights without alpha" "$dir/ramp.pgm" --heights alpha
expect_error "an unknown option" "$dir/ramp.pgm" --bogus
expect_error "a missing value" "$dir/ramp.pgm" --scale
expect_error "a value that is not a number" "$dir/ramp.pgm" --scale 2x
expect_error "NaN" "$dir/ramp.pgm" --scale nan
expect_error "0 samples" "$dir/ramp.pgm" --samples 0
expect_error "shadow above 1" "$dir/ramp.pgm" --shadow 1.5
expect_error "an unknown output type" "$dir/ramp.pgm" -o "$dir/out.jpg"
expect_error "one output for two files" "$dir/ramp.pgm" "$dir/flat.pgm" -o "$dir/out.tga"
expect_error "output over the input" "$dir/out.tga" -o "$dir/out.tga"
expect_error "a folder that does not exist" "$dir/ramp.pgm" -o "$dir/missing/out.tga"

[ "$failures" -eq 0 ] && echo "passed" || echo "FAILED"
[ "$failures" -eq 0 ]
