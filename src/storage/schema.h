#pragma once
namespace zn {
constexpr int kSchemaVersion = 2;
extern const char* kWorkspaceSchemaV1;
extern const char* kWorkspaceMigrateV2;   // v1 -> v2: personal diary (additive, never touches v1 tables)
extern const char* kLocalSchema;
}  // namespace zn
