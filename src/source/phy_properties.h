#pragma once
#include "model_toolchain/physics.h"
#include <cmath>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace model_toolchain {
// Flat KeyValues profile seen in classic/fast/poison. No invented recovery for
// nested/escaped/unknown dialects: caller reports them unsupported.
struct PhySolidProperty { unsigned index; std::string name; };
struct PhyJointProperty { unsigned parent, child; };
struct PhyProperties {
  std::vector<PhySolidProperty> solids;
  std::vector<PhyJointProperty> joints;
  PhysicsDocument document;
};
inline std::string inspect_phy_properties(const std::string &text,
                                          std::size_t solids,
                                          PhyProperties* decoded = nullptr) {
  std::size_t at = 0, tokens = 0;
  auto token = [&]() {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\n' ||
                                text[at] == '\r' || text[at] == '\t'))
      ++at;
    if (++tokens > 200000)
      throw std::runtime_error("PHY property token budget exceeded");
    if (at == text.size() || text[at] == '\0') {
      for (; at < text.size(); ++at)
        if (text[at] != 0)
          throw std::runtime_error("PHY data after text terminator");
      return std::string{};
    }
    if (text[at] == '{' || text[at] == '}')
      return std::string(1, text[at++]);
    std::string result;
    if (text[at] == '"') {
      ++at;
      while (at < text.size() && text[at] != '"') {
        auto c = static_cast<unsigned char>(text[at++]);
        if (c < 32 || c == '\\')
          throw std::runtime_error("PHY property string unsupported");
        result += char(c);
        if (result.size() > 4096)
          throw std::runtime_error("PHY property string budget exceeded");
      }
      if (at == text.size())
        throw std::runtime_error("PHY unterminated property string");
      ++at;
    } else {
      while (at < text.size() && text[at] != ' ' && text[at] != '\t' &&
             text[at] != '\n' && text[at] != '\r' && text[at] != '{' &&
             text[at] != '}') {
        auto c = static_cast<unsigned char>(text[at++]);
        if (c < 33 || c > 126)
          throw std::runtime_error("PHY bare token unsupported");
        result += char(c);
        if (result.size() > 4096)
          throw std::runtime_error("PHY token budget exceeded");
      }
    }
    return result;
  };
  std::set<unsigned> indices;
  std::size_t joints = 0, blocks = 0;
  for (auto kind = token(); !kind.empty(); kind = token()) {
    if (++blocks > 16384)
      throw std::runtime_error("PHY block budget exceeded");
    if (token() != "{")
      throw std::runtime_error("PHY expected property block");
    std::vector<std::pair<std::string, std::string>> fields;
    for (auto key = token(); key != "}"; key = token()) {
      if (key.empty() || key == "{")
        throw std::runtime_error("PHY nested/truncated property block");
      auto value = token();
      if (value.empty() || value == "{" || value == "}")
        throw std::runtime_error("PHY property value missing");
      fields.emplace_back(key, value);
    }
    if(decoded) decoded->document.blocks.push_back({kind,fields});
    auto one = [&](const std::string &key) {
      std::string value;
      bool found = false;
      for (const auto &field : fields)
        if (field.first == key) {
          if (found)
            throw std::runtime_error("PHY duplicate semantic property");
          found = true;
          value = field.second;
        }
      if (!found)
        throw std::runtime_error("PHY required property missing");
      return value;
    };
    auto number = [&](const std::string &key) {
      auto value = one(key);
      char *end = nullptr;
      auto n = std::strtod(value.c_str(), &end);
      if (end != value.c_str() + value.size() || !std::isfinite(n))
        throw std::runtime_error("PHY numeric property invalid");
      return n;
    };
    auto index = [&](const std::string &key) {
      auto n = number(key);
      if (n < 0 || n >= double(solids) || std::floor(n) != n)
        throw std::runtime_error("PHY solid index invalid");
      return unsigned(n);
    };
    if (kind == "solid") {
      if (!indices.insert(index("index")).second)
        throw std::runtime_error("PHY duplicate solid index");
      auto name = one("name");
      if (decoded) decoded->solids.push_back({index("index"), name});
      for(const auto& field:fields) {
        if(field.first=="inertia"||field.first=="volume"||field.first=="drag"||field.first=="massbias")
          if(number(field.first)<0)throw std::runtime_error("PHY negative optional physical property");
        if(field.first=="surfaceprop"||field.first=="parent")one(field.first);
      }
      if(number("mass")<=0)throw std::runtime_error("PHY ragdoll mass must be positive");
      if(decoded) decoded->document.solids.push_back({index("index"),name,number("mass"),number("damping"),number("rotdamping"),{}});
      for (auto key : {"mass", "damping", "rotdamping"})
        if (number(key) < 0)
          throw std::runtime_error("PHY negative physical property");
    } else if (kind == "ragdollconstraint") {
      if (index("parent") == index("child"))
        throw std::runtime_error("PHY self constraint");
      for (auto axis : {"x", "y", "z"}) {
        const std::string a(axis);
        if (number(a + "min") > number(a + "max") || number(a + "friction") < 0)
          throw std::runtime_error("PHY constraint range invalid");
      }
      if (decoded) {
        decoded->joints.push_back({index("parent"), index("child")});
        PhysicsJoint joint{index("parent"),index("child"),{}};
        for(unsigned i=0;i<3;++i){const std::string axis(1,"xyz"[i]);joint.axes[i]={number(axis+"min"),number(axis+"max"),number(axis+"friction")};}
        decoded->document.joints.push_back(joint);
      }
      ++joints;
    } else if(kind=="animatedfriction") {
      for(auto key:{"animfrictionmin","animfrictionmax","animfrictiontimein","animfrictiontimeout","animfrictiontimehold"})
        if(number(key)<0)throw std::runtime_error("PHY negative animated friction");
      if(number("animfrictionmin")>number("animfrictionmax"))throw std::runtime_error("PHY animated friction range invalid");
    }
  }
  if (indices.size() != solids)
    throw std::runtime_error("PHY solid properties incomplete");
  return "\"propertyBlocks\":" + std::to_string(blocks) +
         ",\"solidPropertyCount\":" + std::to_string(indices.size()) +
         ",\"constraintCount\":" + std::to_string(joints) +
         ",\"constraintRecordsChecked\":true";
}
} // namespace model_toolchain
