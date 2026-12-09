// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_ENGINE_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_ENGINE_H_

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/app_lifecycle_state.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/linux_next/compositor.h"
#include "flutter/shell/platform/linux_next/egl_manager.h"
#include "flutter/shell/platform/linux_next/flutter_linux_application.h"
#include "flutter/shell/platform/linux_next/flutter_linux_view.h"
#include "flutter/shell/platform/linux_next/keyboard_manager.h"
#include "flutter/shell/platform/linux_next/mouse_cursor_plugin.h"
#include "flutter/shell/platform/linux_next/platform_handler.h"
#include "flutter/shell/platform/linux_next/platform_messenger.h"
#include "flutter/shell/platform/linux_next/platform_view_manager.h"
#include "flutter/shell/platform/linux_next/plugin_messenger.h"
#include "flutter/shell/platform/linux_next/public/flutter_linux_result.h"
#include "flutter/shell/platform/linux_next/scoped_event_loop.h"
#include "flutter/shell/platform/linux_next/texture_registrar.h"
#include "flutter/shell/platform/linux_next/vsync_predictor.h"

namespace flutter {

class WindowManager;

// The engine always has a view with this ID, which apps that use runApp
// render into. It's used by the first view created, and is added to and
// removed from the engine differently to other views.
constexpr FlutterViewId kImplicitViewId = 0;

// An instance of a Flutter engine, and the platform resources it uses.
//
// The engine must be created, run and destroyed on the application's platform
// thread. Multiple engines may share an application.
class FlutterLinuxEngine : public PlatformMessenger,
                           public AtspiApplication::Observer,
                           public DesktopSettings::Observer,
                           public NativeDisplay::OutputObserver,
                           public TextureRegistrar::Delegate {
 public:
  struct Properties {
    std::filesystem::path assets_path;
    std::filesystem::path icu_data_path;
    std::filesystem::path aot_library_path;
    std::string dart_entrypoint;
    std::vector<std::string> dart_entrypoint_arguments;
  };

  // Creates an engine in |application|, which must outlive the engine.
  // Returns nullptr on failure. Sets |result| to the result.
  static std::unique_ptr<FlutterLinuxEngine> Create(
      FlutterLinuxApplication* application,
      Properties properties,
      FlutterLinuxResult* result);

  ~FlutterLinuxEngine() override;

  // Returns the engine with the ID given to the framework, or nullptr if there
  // is no such engine.
  static FlutterLinuxEngine* FromEngineId(int64_t engine_id);

  // Starts running Dart code.
  //
  // Must only be called once; calling it more than once is a programming
  // error.
  FlutterLinuxResult Run();

  // Returns true if the engine is running.
  bool running() const { return engine_ != nullptr; }

  // The embedder API functions the engine calls, which tests can replace.
  FlutterEngineProcTable& embedder_api() { return embedder_api_; }

  // Stops the engine. Returns true if the engine was stopped or was not
  // running.
  bool Stop();

  FlutterLinuxApplication* application() const { return application_; }

  // Returns true if rendering with Impeller, which is the default unless
  // disabled with --enable-impeller=false.
  bool IsImpellerEnabled() const;

  // The EGL contexts the engine renders with.
  EGLManager* egl() const { return egl_.get(); }

  // Presents the frames the engine renders.
  Compositor* compositor() const { return compositor_.get(); }

  // Creates a view shown in a new top-level window of the given logical
  // size. Returns nullptr on failure. Sets |result| to the result.
  std::unique_ptr<FlutterLinuxView> CreateView(int width,
                                               int height,
                                               FlutterLinuxResult* result);

  // Creates a view for the framework, shown in a new window. Returns nullptr
  // on failure.
  std::unique_ptr<FlutterLinuxView> CreateView(
      const Window::Params& params,
      FlutterLinuxView::Sizing sizing,
      const FlutterLinuxView::Constraints& constraints);

  // Manages the windows created by the framework.
  WindowManager* window_manager() const { return window_manager_.get(); }

  // Detaches |view| from the engine before it is destroyed.
  void RemoveView(FlutterLinuxView* view);

  // The view shown in |window|, or nullptr.
  FlutterLinuxView* FindViewForWindow(const Window* window) const;

  // Informs the engine of the size of a view.
  void SendWindowMetrics(const FlutterWindowMetricsEvent& event);

  // Sends pointer events to the engine.
  void SendPointerEvents(const FlutterPointerEvent* events, size_t count);

  // Sends a key event to the engine. |callback| is called with whether the
  // framework handled it, and may be empty.
  void SendKeyEvent(const FlutterKeyEvent& event,
                    std::function<void(bool handled)> callback);

  // Handles keyboard input for the engine's views.
  KeyboardManager* keyboard_manager() const { return keyboard_manager_.get(); }

  // The cursor to show over the engine's views, a wp_cursor_shape_device_v1
  // shape or kHiddenCursorShape.
  uint32_t cursor() const { return mouse_cursor_plugin_->cursor(); }

  // The messenger plugins use to communicate with the framework.
  PluginMessenger* plugin_messenger() const { return plugin_messenger_; }

  // The event loop plugins use, whose tasks and watches are stopped when the
  // engine is destroyed.
  ScopedEventLoop* plugin_event_loop() const {
    return plugin_event_loop_.get();
  }

  // |PlatformMessenger|
  void SendMessage(const std::string& channel,
                   const std::vector<uint8_t>& message,
                   ReplyCallback reply) override;

  // |PlatformMessenger|
  void SetMessageHandler(const std::string& channel,
                         MessageHandler handler) override;

  // Called when the user requests a view be closed.
  void OnViewCloseRequested(FlutterLinuxView* view);

  // Called when a frame from any view has been shown on the screen. Times
  // are in nanoseconds on CLOCK_MONOTONIC. |refresh_ns| is zero if unknown.
  void OnFramePresented(uint64_t presentation_time_ns, uint64_t refresh_ns);

  // Called when the compositor is ready for another frame from any view.
  void OnFrameDone();

  // Performs a semantics action on a node in a view.
  void SendSemanticsAction(FlutterViewId view_id,
                           uint64_t node_id,
                           FlutterSemanticsAction action,
                           const std::vector<uint8_t>& data);

  // |AtspiApplication::Observer|
  void OnAccessibilityEnabledChanged(bool enabled) override;

  // |NativeDisplay::OutputObserver|
  void OnOutputsChanged() override;

  // |DesktopSettings::Observer|
  void OnDesktopSettingsChanged() override;

  // Tells the framework if the application is focused, visible or hidden,
  // if that has changed since it was last told.
  void UpdateLifecycleState();

  // The textures plugins have registered.
  TextureRegistrar* texture_registrar() { return texture_registrar_.get(); }

  // The platform views plugins provide.
  PlatformViewManager* platform_view_manager() {
    return platform_view_manager_.get();
  }

  // |TextureRegistrar::Delegate|
  bool IsEngineRunning() const override;

  // Draws the last frame again, e.g. to show a new platform view buffer
  // where views are drawn into frames. Called on the platform thread.
  void RedrawLastFrame();

  // |TextureRegistrar::Delegate|
  bool RegisterExternalTexture(int64_t texture_id) override;

  // |TextureRegistrar::Delegate|
  void UnregisterExternalTexture(int64_t texture_id) override;

  // |TextureRegistrar::Delegate|
  void MarkExternalTextureFrameAvailable(int64_t texture_id) override;

  // |TextureRegistrar::Delegate|
  bool PostRasterTask(std::function<void()> task) override;

  // |TextureRegistrar::Delegate|
  void PostPlatformTask(std::function<void()> task) override;

  // |TextureRegistrar::Delegate|
  void RunWithContext(const std::function<void()>& task) override;

 private:
  FlutterLinuxEngine(FlutterLinuxApplication* application,
                     Properties properties);

  bool Initialize();

  // Adds |view| to the views shown by the engine and the framework.
  std::unique_ptr<FlutterLinuxView> AddView(
      std::unique_ptr<FlutterLinuxView> view);

  // Tells the running engine about the outputs views can be shown on.
  void SendDisplays();

  // Tells the running engine about |view|.
  void AddViewToEngine(FlutterLinuxView* view);

  // Tells the running engine |view| has been removed.
  void RemoveViewFromEngine(FlutterLinuxView* view);

  // Posts a Flutter task to be run on the platform thread.
  void PostFlutterTask(FlutterTask task, uint64_t target_time_nanos);

  // Responds to a request from the engine for the next vsync.
  void OnVsyncRequest(intptr_t baton);

  // True if no view can show a new frame until the compositor has handled
  // the frames already presented.
  bool IsThrottled() const;

  // Shows |shape| if the pointer is over one of the engine's views.
  void OnCursorChanged(uint32_t shape);

  // Responds to a message from the framework.
  void HandlePlatformMessage(const FlutterPlatformMessage* message);

  // Applies changes to a view's semantics tree.
  void OnSemanticsUpdate(const FlutterSemanticsUpdate2* update);

  // Sends the user's preferences to the framework.
  void SendSettings();

  // Sends the user's preferred locales to the framework.
  void SendLocales();

  // Plays the alert sound.
  void RingBell();

  // Handles a message on the flutter/accessibility channel.
  void HandleAccessibilityMessage(const uint8_t* data, size_t size);

  FlutterRendererConfig GetRendererConfig();

  FlutterLinuxApplication* application_;
  Properties properties_;

  // The flutter tool passes engine switches (e.g. the VM service port) in the
  // environment.
  std::vector<std::string> switches_;

  FlutterEngineProcTable embedder_api_ = {};
  FLUTTER_API_SYMBOL(FlutterEngine) engine_ = nullptr;
  FlutterEngineAOTData aot_data_ = nullptr;

  std::unique_ptr<EGLManager> egl_;
  std::unique_ptr<Compositor> compositor_;
  std::unique_ptr<TextureRegistrar> texture_registrar_;
  std::unique_ptr<PlatformViewManager> platform_view_manager_;

  // Predicts when to draw frames, from when previous frames were shown.
  VsyncPredictor vsync_predictor_;

  // A vsync request waiting for the compositor to be ready for a new frame.
  std::optional<intptr_t> pending_vsync_baton_;

  // Handlers for messages from the framework, by channel.
  std::map<std::string, MessageHandler> message_handlers_;

  std::unique_ptr<KeyboardManager> keyboard_manager_;
  std::unique_ptr<MouseCursorPlugin> mouse_cursor_plugin_;
  std::unique_ptr<PlatformHandler> platform_handler_;

  // The lifecycle state last sent to the framework.
  std::optional<AppLifecycleState> lifecycle_state_;

  // The views shown by this engine. Owned by their view controllers.
  std::map<FlutterViewId, FlutterLinuxView*> views_;
  FlutterViewId next_view_id_ = 0;

  std::unique_ptr<WindowManager> window_manager_;

  // The messenger plugins use. Reference counted as messages may still be
  // in flight when the engine is destroyed.
  PluginMessenger* plugin_messenger_ = nullptr;

  std::unique_ptr<ScopedEventLoop> plugin_event_loop_;

  // Tasks posted to the shared event loop hold a weak reference to this, so
  // they don't run after the engine is destroyed.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterLinuxEngine);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_ENGINE_H_
