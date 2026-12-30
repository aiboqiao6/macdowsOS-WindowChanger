#pragma once

// Test-only snapshots taken on the widget thread, independently of desktop event delivery.
namespace qt_fixture {
inline constexpr wchar_t RequestAtShow[] = L"WindowChanger.QtFixture.RequestAtShow";
inline constexpr wchar_t ModuleAtShow[] = L"WindowChanger.QtFixture.ModuleAtShow";
inline constexpr wchar_t ReplyAtShow[] = L"WindowChanger.QtFixture.ReplyAtShow";
inline constexpr wchar_t ApplyPhase[] = L"WindowChanger.QtFixture.ApplyPhase";
inline constexpr wchar_t ApplyReply[] = L"WindowChanger.QtFixture.ApplyReply";
} // namespace qt_fixture
