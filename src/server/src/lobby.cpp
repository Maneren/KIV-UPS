#include <algorithm>
#include <cassert>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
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
    if (auto client = connection_of(*member)) {
      out.push_back({.recipient = std::move(client), .message = message});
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
