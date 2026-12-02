#!/bin/bash
#
# Builds the demo app with the GTK embedder and with the next embedder, both in
# profile mode with a locally built engine. The bundles are copied to
# build/demo/gtk and build/demo/new, so they can be run at any time with
# run_gtk.sh and run_new.sh.

set -e -u -o pipefail

main() {
  local demo_dir repo engine_src flutter
  demo_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  repo="$(git -C "$demo_dir" rev-parse --show-toplevel)"
  engine_src="$repo/engine/src"
  flutter="$repo/bin/flutter --no-version-check"
  local out="$demo_dir/build/demo"
  local engine_flags=(--local-engine-src-path "$engine_src" --local-engine=host_profile --local-engine-host=host_profile)

  if [ ! -f "$engine_src/out/host_profile/build.ninja" ]; then
    echo "Configure the profile engine first, in engine/src:" >&2
    echo "  ./flutter/tools/gn --runtime-mode=profile --ccache --no-lto" >&2
    exit 1
  fi

  OUT=out/host_profile "$engine_src/build.sh" \
    flutter/shell/platform/linux:linux \
    flutter/shell/platform/linux_next:linux_next \
    gen_snapshot flutter_patched_sdk dart_sdk \
    flutter/shell/vmservice:vmservice_snapshot

  # Window size, so both versions match.
  local width height
  read -r width height < <(sed -n 's/.*FlutterDesktopView::create(engine, \([0-9]*\), \([0-9]*\)).*/\1 \2/p' \
    "$demo_dir/linux_next/runner/main.cc")

  echo "=== Building with the GTK embedder"
  rm -rf "$out/gtk_project"
  mkdir -p "$out"
  $flutter create --platforms linux --project-name embedder_demo --org dev.flutter \
    --no-pub "$out/gtk_project" > /dev/null
  rm -rf "$out/gtk_project/lib" "$out/gtk_project/test" "$out/gtk_project/analysis_options.yaml"
  cp -r "$demo_dir/lib" "$demo_dir/pubspec.yaml" "$out/gtk_project/"
  # Use the same window size as the next embedder's runner.
  sed -i "s/gtk_window_set_default_size(window, [0-9]*, [0-9]*)/gtk_window_set_default_size(window, $width, $height)/" \
    "$out/gtk_project/linux/runner/my_application.cc"
  grep -q "gtk_window_set_default_size(window, $width, $height)" \
    "$out/gtk_project/linux/runner/my_application.cc"
  (cd "$out/gtk_project" && $flutter build linux --profile "${engine_flags[@]}")
  rm -rf "$out/gtk"
  cp -r "$out/gtk_project/build/linux/x64/profile/bundle" "$out/gtk"

  echo "=== Building with the next embedder"
  (cd "$demo_dir" && $flutter build linux-next --profile "${engine_flags[@]}")
  rm -rf "$out/new"
  cp -r "$demo_dir/build/linux_next/x64/profile/bundle" "$out/new"

  echo
  echo "Done. Run with:"
  echo "  $demo_dir/run_gtk.sh"
  echo "  $demo_dir/run_new.sh"
}

main "$@"; exit
