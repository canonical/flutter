// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/platform_handler.h"

#include <string>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/common/json_message_codec.h"
#include "flutter/shell/platform/common/json_method_codec.h"

namespace flutter {

namespace {

constexpr char kChannelName[] = "flutter/platform";

constexpr char kExitApplicationMethod[] = "System.exitApplication";
constexpr char kRequestAppExitMethod[] = "System.requestAppExit";
constexpr char kInitializationCompleteMethod[] =
    "System.initializationComplete";
constexpr char kSystemNavigatorPopMethod[] = "SystemNavigator.pop";
constexpr char kHapticFeedbackMethod[] = "HapticFeedback.vibrate";
// SystemChrome methods control mobile system UI, so have no effect.
constexpr char kSystemChromePrefix[] = "SystemChrome.";

constexpr char kExitTypeKey[] = "type";
constexpr char kExitTypeCancelable[] = "cancelable";
constexpr char kExitResponseKey[] = "response";
constexpr char kExitResponseCancel[] = "cancel";
constexpr char kExitResponseExit[] = "exit";

std::vector<uint8_t> EncodeExitResponse(bool exit) {
  rapidjson::Document result(rapidjson::kObjectType);
  result.AddMember(
      kExitResponseKey,
      rapidjson::StringRef(exit ? kExitResponseExit : kExitResponseCancel),
      result.GetAllocator());
  return *JsonMethodCodec::GetInstance().EncodeSuccessEnvelope(&result);
}

}  // namespace

PlatformHandler::PlatformHandler(PlatformMessenger* messenger,
                                 std::function<void()> on_exit)
    : messenger_(messenger), on_exit_(std::move(on_exit)) {
  messenger_->SetMessageHandler(
      kChannelName, [this](const uint8_t* data, size_t size,
                           const PlatformMessenger::ResponseCallback& respond) {
        HandleMethodCall(data, size, respond);
      });
}

PlatformHandler::~PlatformHandler() {
  messenger_->SetMessageHandler(kChannelName, nullptr);
}

void PlatformHandler::RequestAppExit() {
  if (!initialization_complete_) {
    on_exit_();
    return;
  }
  SendRequestAppExit(kExitTypeCancelable, [this](bool exit) {
    if (exit) {
      on_exit_();
    }
  });
}

void PlatformHandler::HandleMethodCall(
    const uint8_t* data,
    size_t size,
    const PlatformMessenger::ResponseCallback& respond) {
  const JsonMethodCodec& codec = JsonMethodCodec::GetInstance();
  std::unique_ptr<MethodCall<rapidjson::Document>> call =
      codec.DecodeMethodCall(data, size);
  if (call == nullptr) {
    FML_LOG(ERROR) << "Failed to decode platform method call";
    respond({});
    return;
  }

  const std::string& method = call->method_name();
  const rapidjson::Document* args = call->arguments();

  if (method == kExitApplicationMethod) {
    std::string type;
    if (args != nullptr && args->IsObject() && args->HasMember(kExitTypeKey) &&
        (*args)[kExitTypeKey].IsString()) {
      type = (*args)[kExitTypeKey].GetString();
    }
    // Exits immediately if required, or if the framework can't be asked.
    if (type != kExitTypeCancelable || !initialization_complete_) {
      respond(EncodeExitResponse(true));
      on_exit_();
      return;
    }
    SendRequestAppExit(kExitTypeCancelable, [this, respond](bool exit) {
      respond(EncodeExitResponse(exit));
      if (exit) {
        on_exit_();
      }
    });
  } else if (method == kInitializationCompleteMethod) {
    initialization_complete_ = true;
    respond(*codec.EncodeSuccessEnvelope());
  } else if (method == kSystemNavigatorPopMethod) {
    respond(*codec.EncodeSuccessEnvelope());
    on_exit_();
  } else if (method == kHapticFeedbackMethod ||
             method.starts_with(kSystemChromePrefix)) {
    respond(*codec.EncodeSuccessEnvelope());
  } else {
    respond({});
  }
}

void PlatformHandler::SendRequestAppExit(
    const char* type,
    std::function<void(bool exit)> callback) {
  auto args = std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
  args->AddMember(kExitTypeKey, rapidjson::StringRef(type),
                  args->GetAllocator());
  MethodCall<rapidjson::Document> call(kRequestAppExitMethod, std::move(args));
  messenger_->SendMessage(
      kChannelName, *JsonMethodCodec::GetInstance().EncodeMethodCall(call),
      [alive = std::weak_ptr<bool>(alive_), callback = std::move(callback)](
          const uint8_t* data, size_t size) {
        if (alive.expired()) {
          return;
        }
        // The application exits unless the framework cancels it, so it can
        // always be closed.
        bool exit = true;
        if (data != nullptr && size > 0) {
          // A successful response is a single element array with the result.
          std::unique_ptr<rapidjson::Document> envelope =
              JsonMessageCodec::GetInstance().DecodeMessage(data, size);
          if (envelope != nullptr && envelope->IsArray() &&
              envelope->Size() == 1) {
            const rapidjson::Value& value = (*envelope)[0];
            if (value.IsObject() && value.HasMember(kExitResponseKey) &&
                value[kExitResponseKey].IsString()) {
              exit = std::string(value[kExitResponseKey].GetString()) !=
                     kExitResponseCancel;
            }
          }
        }
        callback(exit);
      });
}

}  // namespace flutter
