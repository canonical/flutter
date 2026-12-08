// Copyright 2014 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <flutter_linux/flutter_linux.h>

#include <iostream>
#include <memory>

#include "battery_plugin.h"
#include "flutter/generated_plugin_registrant.h"

int main(int argc, char** argv) {
  flutter::FlutterDesktopResult result;
  auto application = flutter::FlutterDesktopApplication::create(&result);
  if (!application) {
    std::cerr << "Failed to create Flutter application: "
              << flutter::to_string(result) << "\n";
    return 1;
  }

  flutter::FlutterDesktopEngineProperties properties;
  // Paths are relative to the directory containing the executable.
  properties.assets_path = "data/flutter_assets";
  properties.icu_data_path = "data/icudtl.dat";
  properties.aot_library_path = "lib/libapp.so";
  properties.dart_entrypoint_arguments.assign(argv + 1, argv + argc);

  auto engine =
      flutter::FlutterDesktopEngine::create(application, properties, &result);
  if (!engine) {
    std::cerr << "Failed to create Flutter engine: "
              << flutter::to_string(result) << "\n";
    return 1;
  }
  RegisterPlugins(*engine);
  engine->add_plugin(std::make_unique<BatteryPlugin>(*engine));

  auto view = flutter::FlutterDesktopView::create(engine, 1280, 720, &result);
  if (!view) {
    std::cerr << "Failed to create Flutter view: " << flutter::to_string(result)
              << "\n";
    return 1;
  }
  view->set_title(WINDOW_TITLE);
  view->set_application_id(APPLICATION_ID);

  if (!engine->run(&result)) {
    std::cerr << "Failed to run Flutter engine: " << flutter::to_string(result)
              << "\n";
    return 1;
  }

  // Runs until the window is closed.
  application->run();

  return 0;
}
