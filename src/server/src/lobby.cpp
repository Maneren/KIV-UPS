#include <algorithm>
#include <cassert>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <proto/message.hpp>
#include <server/client.hpp>
#include <server/lobby.hpp>
#include <server/session.hpp>
#include <utility>
#include <vector>

namespace server {

Member &Lobby::add(std::shared_ptr<Session> session, hive::Player color) {
  // NOLINTNEXTLINE(misc-static-assert)
  assert(!is_full());
  members_.push_back({.session = std::move(session), .color = color});
  return members_.back();
}

Member *Lobby::find(const Session *session) {
  const auto found = std::ranges::find(
    members_, session, [](const Member &member) { return member.session.get(); }
  );
  return found == members_.end() ? nullptr : &*found;
}

const Member *Lobby::find(const Session *session) const {
  const auto found = std::ranges::find(
    members_, session, [](const Member &member) { return member.session.get(); }
  );
  return found == members_.end() ? nullptr : &*found;
}

Member *Lobby::find_opponent(const Session *session) {
  const auto found = std::ranges::find_if(
    members_,
    [session](const Member &member) { return member.session.get() != session; }
  );
  return found == members_.end() ? nullptr : &*found;
}

const Member *Lobby::find_opponent(const Session *session) const {
  const auto found = std::ranges::find_if(
    members_,
    [session](const Member &member) { return member.session.get() != session; }
  );
  return found == members_.end() ? nullptr : &*found;
}

bool Lobby::remove(const Session *session) {
  const auto found = std::ranges::find(
    members_, session, [](const Member &member) { return member.session.get(); }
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
         std::ranges::all_of(members_, [](const Member &member) {
           return member.rematch_vote;
         });
}

void Lobby::start(hive::Game game) {
  in_game_ = true;
  game_ = std::move(game);
  for (auto &member : members_) {
    member.rematch_vote = false;
  }
}

Deliveries Lobby::broadcast(const proto::Message &message) const {
  Deliveries out;
  out.reserve(members_.size());
  for (const auto &member : members_) {
    if (auto client = connection_of(*member.session)) {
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
    .opponent = opponent == nullptr ? std::string{} : opponent->session->nick,
    .current = game_.current_player(),
    .result = game_.result(),
    .white_turns = game_.turns_taken(hive::Player::White),
    .black_turns = game_.turns_taken(hive::Player::Black),
    .stacks = std::move(stacks),
  };
}

} // namespace server
