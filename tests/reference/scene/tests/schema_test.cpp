// What a package can hold of a 3D picture, against what this renderer was told of: a kind, a field or a value that the
// schema gains fails here until package.cpp draws it, refuses it by name, or it is written down as no part of a picture.
#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>

#include "palladion/ir/schema.h"

namespace {

using Names = std::set<std::string>;
const auto& schema() { return palladion::ir::schema(); }

Names fields(const char* table) {
  Names out;
  for (const reflection::Field* f : *palladion::ir::object(std::string("palladion.schema.") + table).fields())
    if (!f->deprecated() && !f->name()->str().ends_with("_type")) out.insert(f->name()->str());
  return out;
}
Names values(const std::string& name) {
  Names out;
  for (const reflection::Enum* e : *schema().enums())
    if (e->name()->str() == "palladion.schema." + name)
      for (const reflection::EnumVal* v : *e->values()) out.insert(v->name()->str());
  return out;
}

TEST(ExactSceneSchema, EveryFieldIsKnown) {
  // Drawn or refused in package.cpp, but for those said to be no picture's.
  static const char* kSurface = "Surface";
  std::map<std::string, Names> known = {
      {"Composition", {"nodes", "background", "background_of", "look", "generated", "effects", "finish", "camera",
                       // read by the evaluator, or of 2D, sound and time
                       "expr", "tracks", "timing", "cues", "frame_size", "narrations", "reads", "layout_poses", "view_group", "sounds", "claims",
                       "column_reads", "names",
                       "laid_for"}},  // the engine's own, of a view, which a surface that wears one is refused for
      {"Node", {"parent", "key", "type_name", "kind", "properties", "blend", "part", "isolate", "label",
                "id", "embedding", "domain", "shown_frame", "own_time", "at_opening",  // as evaluated
                "provenance", "layout_item", "avoid", "mask_kind",
                "order_by", "world", "cut_by"}},
      {"Group", {"space"}},  // of a place beside the scene, which its group hides
      {kSurface, {"source", "double_sided", "color_by", "lines", "casts_shadows", "maps", "cut", "shader", "lights_others", "strand", "scale_tilt",
                   "body", "body_with", "inside", "at_rest",  // of what a Cutter leaves
                   "closed", "closed_box", "clear",
                   "bend"}},
      {"ColorBy", {"value", "formula", "palette", "interpolation", "automatic", "low", "high",
                   "scale", "of"}},
      {"ColorScale", {"stops", "interpolation", "spacing"}},
      {"SampledMesh", {"mesh", "samples", "sample_step", "between", "values",
                       "uv_area"}},  // for an engine's smaller copies of images
      {"ShapeSample", {"points", "low", "high", "fastest"}},
      {"ShapeMesh", {"points", "indices", "vertices", "shares", "uvs", "colors",
                     "numbers"}},  // of what reads its points, which no picture does
      {"SkinnedMesh", {"mesh", "skin", "rig", "part", "slot"}},
      // By eval/rig.h and eval/skin.h.
      {"Rig", {"program", "inputs", "values", "readings",
               "rest"}},  // of a bake that brings a figure from its rest alone; in a picture that input is as `values` says
      {"SkinData", {"rest", "stages", "boxes", "margin"}},
      {"SkinStage", {"keys", "joints", "lattice", "smooth", "thickness", "shares", "divide"}},
      {"ParametricSurface", {"x", "y", "z", "u_min", "u_max", "v_min", "v_max", "u_samples", "v_samples",
                             "u_patches", "v_patches", "wide_cells"}},  // how an engine cuts what is here cut as finely as its picture needs
      {"MeshResource", {"data"}},
      {"MeshData", {"positions", "normals", "indices", "values", "colors",
                    "uvs", "uvs2", "tangents"}},  // of Surface.maps
      {"Camera", {"projection", "frame_distance", "upright"}},
      {"Light", {"kind", "angular_size", "width", "height", "two_sided", "casts_shadows", "automatic", "mean_color", "area", "middle", "reach", "stands_in",
                 "lights", "casts", "picture", "unseen", "caps"}},  // of the picture the rest
      {"Lines", {"table", "place", "line", "dots", "closed", "width_in", "cap", "covers", "casts_shadows", "most_smear", "width", "color", "light", "shown", "start", "end", "along",
                 "glow"}},  // refused,
      {"Things", {"only", "but"}},
      {"SampledField", {"axes", "columns", "samples", "sample_step", "flow",
                        "followed"}},  // worked out by the build: its columns are numbers like any others then
      {"Column", {"name", "kind", "width", "source", "data", "formula", "rate",
                  "maker", "least", "greatest"}},  // refused
      {"SkyCap", {"direction", "half_angle", "level"}},
  };
  // A schema whose samples may have faces of their own.
  if (fields("ShapeSample").contains("count")) known["ShapeSample"].insert({"mesh", "count", "triangles"}), known["ShapeMesh"].insert({"bare", "owns"});
  // A schema that has clear bodies, and one from before them.
  if (palladion::ir::schema().objects()->LookupByKey("palladion.schema.ClearBody")) known["ClearBody"] = {"ior", "depth", "thin"};
  else known.at(kSurface).erase("clear");
  for (const auto& [table, names] : known) EXPECT_EQ(fields(table.c_str()), names) << table;
}

TEST(ExactSceneSchema, EveryValueIsKnown) {
  const std::map<std::string, Names> known = {
      {"LineWidth", {"Frame", "Space"}},
      {"ColumnSource", {"Constant", "Sampled", "Formula", "Made"}},
      {"LineCap", {"Butt", "Round", "Square"}},
      {"LineGlow", {"None", "Own", "Stated", "Alone"}},
      {"LightKind", {"Directional", "Environment", "Rectangle", "Sky", "Fill", "Ball"}},
      {"SurfaceSource", {"NONE", "ParametricSurface", "MeshResource", "SampledMesh", "SkinnedMesh"}},
      {"ShapeBetween", {"Carried", "Mixed"}},
      {"ScaleSpacing", {"Even", "Ratio"}},
      {"SurfaceMapKind", {"Color", "MetalRoughness", "Normal", "Occlusion", "Emission", "Cut", "Specular", "Coat", "CoatNormal", "Anisotropy", "Sheen", "Inside"}},
      {"SurfaceValue", {"X", "Y", "Z", "Formula", "Vertex"}},
      {"Interpolation", {"Encoded", "Linear", "OkLab"}},
      {"Projection", {"Perspective", "Orthographic"}},
      {"Look", {"Film", "Vivid", "Soft"}},
      {"RadiometricDomain", {"Inherit", "DisplayReferred", "SceneReferred"}},
      {"Embedding", {"Inherit", "Screen", "PlanarInWorld", "Curve3D"}},
      {"Part", {"Content", "Clip", "Mask", "Source"}},
      {"NodeKind",
       {"NONE", "Group", "FlexContainer", "GridContainer", "Tracker", "Camera", "Light", "Surface", "Path2D", "Text", "Equation", "Glyph",
        "GradientStop", "StopList", "LinearGradient", "RadialGradient", "SoftPicture", "ImagePaint", "Shader", "ShaderValue",
        "Table", "FieldPaint", "FieldSet", "Form", "FormLamp", "FormPaint", "FormLight", "WideLight", "RestMesh", "Edge", "EdgePlace", "Copies", "Cutter", "Inside", "SampledField", "Density", "FrameFinish", "ColorScale", "Lines", "Wind", "Pin", "Bake", "Vent",
        "Footage",  // its picture, which no package holds, is refused where a surface wears it
        "SubdivMesh", "VolumeField", "PointSplatCloud", "ImplicitExpr", "Sliced4D", "SpaceDescriptor", "AudioStemNode", "SurfaceMark",  // refused
        "Rig"}},
      {"PropertyId",
       {"Translation", "Rotation", "Angle", "Scale", "Opacity", "Visible", "BaseColor", "Metalness", "Roughness", "Emission", "CutColor", "RestSize", "InsideShare", "LightColor", "Strength",
        "Illuminance", "VerticalFov", "OrthoHeight", "NearClip", "FarClip", "ExposureEv100", "ColorByShare", "Power", "LampRadius", "ConeAngle", "ConeSoftness", "HorizonColor",
        "MotionBlur", "LightSpecular", "LightDiffuse", "Specular", "Coat", "CoatRoughness", "Anisotropy", "AnisotropyTurn", "Sheen", "SheenRoughness",
        "GroundColor", "LayerOpacity", "Skew", "FocusDistance", "Aperture", "LensShift",
        // of 2D and of definitions
        "ZIndex", "FillColor", "FillOpacity", "StrokeColor", "StrokeOpacity", "StrokeWidth", "Value", "StrokeScale", "TrimStart", "TrimEnd",
        "DashOffset", "Geometry", "Choice", "PaintRank", "StopOffset", "GradientFrom", "GradientTo", "BlurSigma",
        "ShaderElement", "ShaderReach", "Order", "FieldOffset", "FieldSoftness", "FieldWeight", "FormMelt", "LampReach", "LightGain", "LightAt",
        "LightSoftness", "WorldChoice", "Distance", "Brightness", "EdgeSoftness", "Grain", "SampleTime", "Strength", "Shade",
        "Age",  // of a Density that is a Cloud, which is refused
        "Bloom", "BloomFrom", "Halation", "Contrast", "ContrastAround", "Saturation", "TintDarks", "TintLights", "FilmGrain", "Exposure",
        "CutColor", "LightShadowed", "PlaneTurn", "Glare", "Vignette", "ScaleRange",
        "MotionBlur",  // of a Lines
        "Velocity", "Gusts", "Slack", "Heat", "Outward", "ContrastColor", "BlurGrowth", "BlurHorizon",
        "GlowColor", "GlowSize", "GlowStrength"}},
  };
  for (const auto& [name, names] : known) EXPECT_EQ(values(name), names) << name;
}

}  // namespace
