// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_SCOPED_EVENT_LOOP_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_SCOPED_EVENT_LOOP_H_

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/linux_next/event_loop.h"

namespace flutter {

// Access to an event loop whose tasks and watches stop when this is shut
// down or destroyed. Used to give plugins access to the event loop for the
// lifetime of their engine.
//
// PostTask may be called from any thread while this exists. Everything else
// must be called on the loop thread.
class ScopedEventLoop {
 public:
  // |event_loop| must outlive this.
  explicit ScopedEventLoop(EventLoop* event_loop);

  // Shuts down, if not already shut down.
  ~ScopedEventLoop();

  // Removes all watches, and destroys tasks that have yet to run without
  // running them. Tasks and watches added afterwards (e.g. by the code being
  // destroyed) are destroyed immediately.
  void Shutdown();

  // Runs |task| on the loop thread after |delay|. The task is destroyed after
  // it runs, or when this is shut down if that is first.
  void PostTask(EventLoop::Task task, std::chrono::nanoseconds delay);

  // See EventLoop::AddWatch. Fails once shut down.
  uint64_t AddWatch(int fd, uint32_t events, EventLoop::WatchCallback callback);

  // See EventLoop::SetWatchEvents. Returns false if the watch wasn't added
  // with this.
  bool SetWatchEvents(uint64_t id, uint32_t events);

  // See EventLoop::RemoveWatch. Ignores watches not added with this.
  void RemoveWatch(uint64_t id);

 private:
  // Runs and destroys the task with |id|, if it hasn't been destroyed.
  void RunTask(uint64_t id);

  EventLoop* event_loop_;

  // Tasks hold a weak reference to this, so they don't run after this is
  // destroyed.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  // Tasks that have yet to run, by ID. Kept here rather than in the event
  // loop so they can be destroyed on shutdown.
  std::mutex tasks_mutex_;
  std::map<uint64_t, EventLoop::Task> tasks_;
  uint64_t next_task_id_ = 1;
  // Only changed on the loop thread, with tasks_mutex_ held.
  bool shut_down_ = false;

  std::set<uint64_t> watches_;

  FML_DISALLOW_COPY_AND_ASSIGN(ScopedEventLoop);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_SCOPED_EVENT_LOOP_H_
