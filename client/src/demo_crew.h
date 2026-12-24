#pragma once
#include <map>
#include <string>
#include <nlohmann/json.hpp>
#include "crew.h"
#include "crew_hub.h"
#include "server_link.h"

namespace gl {
// A made-up crew for the screenshots: people, videos, requests and the owner's
// Admin pages, all relative to now. `match_utc` is when the shared match began.
CrewData demo_crew(const std::string& match_utc);
std::map<std::string, nlohmann::json> demo_admin();
nlohmann::json demo_played(const std::string& match_utc);  // GET /api/played: who was in that match, with their kills
void demo_transfers(TransferBoard& board);
JoinInfo demo_invite();
}  // namespace gl
