#pragma once

// Whether our own receiver picked up the last signal we sent.
enum class SignalCheck { None, Seen, Unclear, NotSeen };
