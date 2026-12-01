// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/scoped_event_loop.h"

#include <algorithm>
#include <utility>

namespace flutter {

ScopedEventLoop::ScopedEventLoop(EventLoop* event_loop)
    : event_loop_(event_loop) {}

ScopedEventLoop::~ScopedEventLoop() {
  Shutdown();
}

void ScopedEventLoop::Shutdown() {
  // Take the tasks and watches before destroying them, as that runs plugin
  // code that may call back into this.
  std::map<uint64_t, EventLoop::Task> tasks;
  {
    std::scoped_lock lock(tasks_mutex_);
    shut_down_ = true;
    tasks.swap(tasks_);
  }
  std::set<uint64_t> watches;
  watches.swap(watches_);

  for (uint64_t id : watches) {
    event_loop_->RemoveWatch(id);
  }
  tasks.clear();
}

void ScopedEventLoop::PostTask(EventLoop::Task task,
                               std::chrono::nanoseconds delay) {
  uint64_t id;
  {
    std::scoped_lock lock(tasks_mutex_);
    if (shut_down_) {
      // The task is destroyed on return, outside the lock.
      return;
    }
    id = next_task_id_++;
    tasks_.emplace(id, std::move(task));
  }

  event_loop_->PostTask(
      [this, alive = std::weak_ptr<bool>(alive_), id]() {
        if (!alive.expired()) {
          RunTask(id);
        }
      },
      EventLoop::Clock::now() +
          std::max(delay, std::chrono::nanoseconds::zero()));
}

void ScopedEventLoop::RunTask(uint64_t id) {
  std::map<uint64_t, EventLoop::Task>::node_type node;
  {
    std::scoped_lock lock(tasks_mutex_);
    node = tasks_.extract(id);
  }
  if (!node.empty()) {
    node.mapped()();
  }
}

uint64_t ScopedEventLoop::AddWatch(int fd,
                                   uint32_t events,
                                   EventLoop::WatchCallback callback) {
  if (shut_down_) {
    return 0;
  }
  uint64_t id = event_loop_->AddWatch(fd, events, std::move(callback));
  if (id != 0) {
    watches_.insert(id);
  }
  return id;
}

bool ScopedEventLoop::SetWatchEvents(uint64_t id, uint32_t events) {
  if (watches_.count(id) == 0) {
    return false;
  }
  return event_loop_->SetWatchEvents(id, events);
}

void ScopedEventLoop::RemoveWatch(uint64_t id) {
  if (watches_.erase(id) != 0) {
    event_loop_->RemoveWatch(id);
  }
}

}  // namespace flutter
