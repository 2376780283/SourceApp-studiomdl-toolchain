#pragma once
#include "model_toolchain/qc_metadata.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace model_toolchain {
struct Diagnostic { std::string severity, message, file; std::size_t line = 0, column = 0; };
struct SmdDocument {
    struct Bone { int id; std::string name; int parent; };
    struct Vertex { int bone; double x,y,z,nx,ny,nz,u,v; std::vector<std::pair<int,double>> weights; };
    struct Pose { int bone; double x,y,z,rx,ry,rz; };
    struct Frame { int time; std::vector<Pose> poses; };
    std::vector<Bone> bones;
    std::vector<Vertex> vertices;
    std::vector<Frame> skeleton;
    // One material name for each triangle, in source order.
    std::vector<std::string> triangleMaterials;
    std::size_t triangles = 0, frames = 0;
};
struct TextureGroup {
    std::string name;
    std::vector<std::vector<std::string>> families;
};
struct Attachment {
    std::string name,bone;
    std::uint32_t flags=0;
    bool absolute=false; // Frontend world-space request; resolved against final bind pose by writer.
    // Row-major bone-local affine transform, Source QC angles in degrees.
    std::array<double,12> local{1,0,0,0,0,1,0,0,0,0,1,0};
};
struct Hitbox {
    int group=0;
    std::string bone,name;
    std::array<double,6> bounds{};
};
struct HitboxSet { std::string name; std::vector<Hitbox> boxes; };
struct SequenceMetadata {
    std::uint32_t flags=0; // Sequence-only flags: snap/hidden/autoplay/realtime.
    double fadeIn=0.2,fadeOut=0.2;
    std::string activity;
    int activityWeight=0;
    std::string entryNode,exitNode;
    std::string cyclePose;
    bool reverseTransition=false;
    struct Event { std::string name,options; int frame=0; };
    std::vector<Event> events;
    struct Layer {
        std::string name;
        bool conditional=false;
        std::string pose; // Empty for parent-frame driven layers.
        std::array<double,4> range{}; // Parent frames or raw pose units.
        std::uint32_t flags=0;
    };
    std::vector<Layer> addLayers; // Ordered unconditional and frame-driven layers.
};
struct PoseParameter {
    std::string name;
    double start=0,end=0,loop=0;
    bool looping=false;
};
struct AnimationWeightList {
    struct Entry { std::string bone; double rotation=1,position=1; };
    std::string name;
    std::vector<Entry> entries;
};
struct AnimationCommand {
    enum class Kind { Compress, NumFrames, NoAnimation, LinearDelta, SplineDelta, Subtract, PreSubtract, Derivative, Weights, Match, WalkFrame, WalkAlign, FixupLoop, RotateTo, AlignTo, CounterRotateTo, MatchBlend, WorldspaceBlend };
    Kind kind;
    int value;
    std::size_t reference=0;
    double scale=1;
    unsigned axes=3;
    std::optional<std::string> bone{};
    std::array<double,3> targetAngles{};
};
struct ProjectDocument {
    std::filesystem::path entry;
    bool checkNormalizedUvs = false;
    std::uint32_t headerFlags = 0;
    std::uint32_t contents = 1;
    QcHeaderMetadata headerMetadata;
    std::string modelName, surfaceProperty="default";
    std::string motionRoot; // Explicit top-level $root; baked into processed samples.
    std::vector<std::pair<std::string,std::string>> jointSurfaceProperties;
    std::vector<std::pair<std::string,std::uint32_t>> jointContents;
    std::vector<std::string> materialDirectories;
    std::vector<TextureGroup> textureGroups;
    std::vector<std::pair<std::string,std::string>> materialRenames;
    std::vector<HitboxSet> hitboxSets;
    std::vector<Attachment> attachments;
    std::vector<std::string> boneMerges;
    std::vector<std::pair<std::string,std::uint32_t>> boneSaveFrames;
    std::vector<std::pair<std::string,std::uint32_t>> screenAlignedBones;
    std::vector<std::pair<std::string,std::string>> boneRenames, boneHierarchy;
    struct Source {
        std::string kind, name, path;
        std::filesystem::path origin;
        std::size_t line = 0, column = 0;
        double fps = 30.0;
        bool loop = false;
        // Canonical dependency selected once using the source-directory stack.
        std::filesystem::path resolvedPath;
        double loadScale = 1.0;
        std::array<double,3> adjustment{0,0,0};
        std::array<double,3> rotation{0,0,1.57079632679489661923};
        std::optional<std::array<int,2>> frameRange; // Inclusive source frame numbers, clamped before baking.
        std::vector<AnimationCommand> commands;
        SequenceMetadata metadata;
        std::optional<std::size_t> animationReference;
        int loopStart=0;
        unsigned lockedMotionAxes=0;
        unsigned motionType=0;
        double motionRollback=0.2;
        struct RecoveredMovement { int endFrame=0; unsigned flags=0; double v0=0,v1=0,angle=0; std::array<double,3> direction{},position{}; };
        std::vector<RecoveredMovement> recoveredMovements;
        bool fudgeLoop=false;
        bool delta=false;
    };
    std::vector<Source> sources;
    std::vector<PoseParameter> poseParameters;
    bool calculateTransitions=false;
    std::vector<std::string> transitionNodes;
    std::vector<std::pair<std::string,std::string>> transitionSkips;
    std::vector<std::array<int,3>> recoveredTransitionRoutes;
    std::vector<AnimationWeightList> weightLists{{"",{}}};
    struct BodyOption { bool blank=false; std::size_t sourceIndex=0; };
    struct BodyGroup { std::string name; std::vector<BodyOption> options; };
    // Ordered selection metadata; studio options reference sources by index.
    std::vector<BodyGroup> bodyGroups;
    std::vector<std::filesystem::path> dependencies;
    struct DependencyEdge {
        std::filesystem::path from, selected;
        std::string requested, kind;
        std::size_t line=0,column=0;
    };
    std::vector<DependencyEdge> dependencyEdges;
};
struct CheckResult {
    ProjectDocument project;
    std::vector<Diagnostic> diagnostics;
    bool ok() const;
};
// Includes resolve from the entry directory. Sources use the persistent cd/pushd/popd stack.
// All resolved paths must remain inside the entry project root after canonicalization.
struct ProjectSearchOptions {
    // Explicit ordered content roots, each also an allowed canonical dependency root.
    std::vector<std::filesystem::path> contentRoots;
};
CheckResult check_qc(const std::filesystem::path& entry, std::size_t maxIncludeDepth = 32,
                     const ProjectSearchOptions& search = {});
SmdDocument parse_smd(const std::filesystem::path& file, std::vector<Diagnostic>& diagnostics);
}
