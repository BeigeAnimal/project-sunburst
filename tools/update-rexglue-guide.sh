#!/bin/sh
# Pull the latest commits from SolarCookies/RexLiveless into thirdparty/rexglue_guide.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
sub="$root/thirdparty/rexglue_guide"

old_rev=$(git -C "$sub" rev-parse --short HEAD)
echo "Fetching latest main from SolarCookies/RexLiveless (currently $old_rev)..."
git -C "$sub" fetch origin main
git -C "$sub" checkout -B main origin/main
new_rev=$(git -C "$sub" rev-parse --short HEAD)

if [ "$old_rev" = "$new_rev" ]; then
  echo "Already at latest upstream commit ($new_rev)."
else
  echo "Updated RexLiveless: $old_rev -> $new_rev"
  git -C "$sub" log --oneline "$old_rev..$new_rev"
fi

echo "Done. Run build-cd2.bat to rebuild, and 'git add thirdparty/rexglue_guide' to record the submodule bump."
