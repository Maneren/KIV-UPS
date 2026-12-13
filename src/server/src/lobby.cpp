#include <algorithm>
#include <cassert>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <iterator>
#include <memory>
#include <optional>
#include <proto/message.hpp>
#include <server/connection.hpp>
#include <server/lobby.hpp>
#include <server/session.hpp>
#include <string_view>
#include <utility>
#include <vector>

namespace server {

Session &Lobby::add(std::shared_ptr<Session> session) {
  // NOLINTNEXTLINE(misc-static-assert)
  assert(!is_full());
  members_.push_back(std::move(session));
  return *members_.back();
}

Session *Lobby::find(const Session *session) {
  const auto found = std::ranges::find(
    members_, session, [](const auto &member) { return member.get(); }
  );
  return found == members_.end() ? nullptr : found->get();
}

const Session *Lobby::find(const Session *session) const {
  const auto found = std::ranges::find(
    members_, session, [](const auto &member) { return member.get(); }
  );
  return found == members_.end() ? nullptr : found->get();
}

std::shared_ptr<Session> Lobby::find(std::string_view nick) {
  const auto found = std::ranges::find(members_, nick, [](const auto &member) {
    return member->nick;
  });
  return found == members_.end() ? nullptr : *found;
}

Session *Lobby::find_opponent(const Session *session) {
  const auto found = std::ranges::find_if(
    members_, [session](const auto &member) { return member.get() != session; }
  );
  return found == members_.end() ? nullptr : found->get();
}

const Session *Lobby::find_opponent(const Session *session) const {
  const auto found = std::ranges::find_if(
    members_, [session](const auto &member) { return member.get() != session; }
  );
  return found == members_.end() ? nullptr : found->get();
}

std::shared_ptr<Session> Lobby::find_any(std::string_view nick) {
  if (auto member = find(nick)) {
    return member;
  }
  return find_queued(nick);
}

bool Lobby::remove(const Session *session) {
  const auto found = std::ranges::find(
    members_, session, [](const auto &member) { return member.get(); }
  );
  if (found == members_.end()) {
    return false;
  }
  members_.erase(found);
  return true;
}

Session &Lobby::enqueue(std::shared_ptr<Session> session) {
  queue_.push_back(std::move(session));
  return *queue_.back();
}

Session *Lobby::find_queued(const Session *session) {
  const auto found = std::ranges::find(queue_, session, [](const auto &queued) {
    return queued.get();
  });
  return found == queue_.end() ? nullptr : found->get();
}

std::shared_ptr<Session> Lobby::find_queued(std::string_view nick) {
  const auto found = std::ranges::find(queue_, nick, [](const auto &queued) {
    return queued->nick;
  });
  return found == queue_.end() ? nullptr : *found;
}

std::optional<std::size_t> Lobby::queue_position(const Session *session) const {
  const auto found = std::ranges::find(queue_, session, [](const auto &queued) {
    return queued.get();
  });
  if (found == queue_.end()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(std::distance(queue_.begin(), found)) + 1;
}

bool Lobby::dequeue(const Session *session) {
  const auto found = std::ranges::find(queue_, session, [](const auto &queued) {
    return queued.get();
  });
  if (found == queue_.end()) {
    return false;
  }
  queue_.erase(found);
  return true;
}

std::shared_ptr<Session> Lobby::pop_queued() {
  if (queue_.empty()) {
    return nullptr;
  }
  auto session = std::move(queue_.front());
  queue_.erase(queue_.begin());
  return session;
}

bool Lobby::vote_rematch(const Session *session) {
  auto *member = find(session);
  if (member == nullptr) {
    return false;
  }
  member->rematch_vote = true;
  return true;
}

bool Lobby::all_voted_rematch() const noexcept {
  return !members_.empty() &&
         std::ranges::all_of(members_, [](const auto &member) {
           return member->rematch_vote;
         });
}

void Lobby::start(hive::Game game) {
  in_game_ = true;
  game_ = std::move(game);
  for (const auto &member : members_) {
    member->rematch_vote = false;
  }
}

void Lobby::reopen_for_waiting() {
  in_game_ = false;
  game_.reset();
  for (const auto &member : members_) {
    member->rematch_vote = false;
  }
}

Deliveries Lobby::broadcast(const proto::Message &message) const {
  Deliveries out;
  out.reserve(members_.size());
  for (const auto &member : members_) {
    if (const auto &client = member->client) {
      out.push_back({.recipient = client, .message = message});
    }
  }
  return out;
}

proto::Message Lobby::resume_message(const Session &session) const {
  const auto *self = find(&session);
  // NOLINTNEXTLINE(misc-static-assert)
  assert(self != nullptr);
  const auto *opponent = find_opponent(&session);

  std::vector<proto::Stack> stacks;
  const auto views = game_.board().stacks();
  stacks.reserve(views.size());
  for (const auto &stack : views) {
    stacks.push_back({.pos = stack.ptr, .pieces = stack.pieces});
  }

  return proto::Resume{
    .color = self->color,
    .opponent = opponent == nullptr ? std::string{} : opponent->nick,
    .current = game_.current_player(),
    .result = game_.result(),
    .white_turns = game_.turns_taken(hive::Player::White),
    .black_turns = game_.turns_taken(hive::Player::Black),
    .stacks = std::move(stacks),
  };
}

} // namespace server
