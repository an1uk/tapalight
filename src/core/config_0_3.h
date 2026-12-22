// Reads what 0.3.0 wrote into config.json in another way than now. It knew two tools, and named them.
#pragma once
#include "core/config.h"
#include "core/json.h"

namespace tl {

// An action that was for one tool becomes the one for any, with that tool.
void renameOldAction(Binding &binding);
void readOldDictation(Json &value, Dictation &dictation);

}  // namespace tl
