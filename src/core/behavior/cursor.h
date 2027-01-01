#pragma once

namespace mapper::core::behavior {
// Unavailable means no reliable observation. It is distinct from Hidden.
enum class Cursor { Unavailable, Hidden, Visible };
}
