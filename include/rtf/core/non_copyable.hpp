#pragma once

namespace rtf {

/// Base class that disables copy construction and copy assignment.
/// Move construction and move assignment remain available.
class NonCopyable {
public:
    NonCopyable()                              = default;
    ~NonCopyable()                             = default;

    NonCopyable(const NonCopyable&)            = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;

    NonCopyable(NonCopyable&&)                 = default;
    NonCopyable& operator=(NonCopyable&&)      = default;
};

} // namespace rtf
