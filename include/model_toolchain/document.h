#pragma once
#include "model_toolchain/frontend.h"
#include <string>
#include <vector>

namespace model_toolchain {
struct ModelDocument {
    struct MaterialSearch { std::string path; };
    struct SourceModel { std::string name, path; SmdDocument geometry; };
    struct Sequence {
        std::string name, path;
        double fps = 30.0;
        bool loop = false;
        std::vector<SmdDocument::Frame> frames;
        std::vector<SmdDocument::Bone> bones;
        SequenceMetadata metadata;
        bool delta=false;
        std::vector<double> weights,positionWeights;
        struct Movement { int endFrame=0; std::uint32_t flags=0; double v0=0,v1=0,angle=0; std::array<double,3> direction{},position{}; };
        std::vector<Movement> movements;
    };
    std::string modelName, surfaceProperty="default";
    std::vector<std::pair<std::string,std::string>> jointSurfaceProperties;
    std::vector<std::pair<std::string,std::uint32_t>> jointContents;
    std::uint32_t headerFlags = 0, contents = 1;
    QcHeaderMetadata headerMetadata;
    std::vector<MaterialSearch> materials;
    std::vector<TextureGroup> textureGroups;
    std::vector<std::pair<std::string,std::string>> materialRenames;
    std::vector<HitboxSet> hitboxSets;
    std::vector<Attachment> attachments;
    std::vector<std::string> boneMerges;
    std::vector<std::pair<std::string,std::uint32_t>> boneSaveFrames;
    std::vector<std::pair<std::string,std::uint32_t>> screenAlignedBones;
    std::vector<SourceModel> models;
    struct BodyOption { bool blank=false; std::size_t modelIndex=0; };
    struct BodyGroup { std::string name; std::vector<BodyOption> options; };
    std::vector<BodyGroup> bodyGroups;
    std::vector<Sequence> sequences;
    std::vector<PoseParameter> poseParameters;
    std::vector<std::string> transitionNodes;
    std::vector<std::uint8_t> transitionGraph;
};
struct DocumentResult {
    ModelDocument document;
    std::vector<Diagnostic> diagnostics;
    bool ok() const;
};
DocumentResult build_document(const std::filesystem::path& entry, std::size_t maxIncludeDepth = 32,
                              const ProjectSearchOptions& search = {});
}
