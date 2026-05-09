#include "ObjColorUtils.hpp"

#include "Model.hpp"

bool obj_color_deal_algo(std::vector<Slic3r::RGBA> & input_colors,
                         std::vector<Slic3r::RGBA> & cluster_colors_from_algo,
                         std::vector<int> &         cluster_labels_from_algo,
                         char &                     cluster_number,
                         int                        max_cluster)
{
    QuantKMeans quant(10);
    quant.apply(input_colors, cluster_colors_from_algo, cluster_labels_from_algo, (int) cluster_number, max_cluster);
    if (cluster_number == -1) {
        return false;
    }
    return true;
}

bool extract_colors_to_obj_dialog(
    Slic3r::Model* model,
    const std::map<int, std::vector<std::string>>& color_group_map,
    const std::unordered_map<int, Slic3r::VolumeColorInfo>& volume_color_data,
    Slic3r::ObjDialogInOut& out)
{
    if (!model || model->objects.empty() || color_group_map.empty() || volume_color_data.empty())
        return false;

    // Pre-decode every (pid, color_index) hex string into RGBA so the
    // per-face loop below is O(1).
    std::map<std::pair<int, int>, Slic3r::RGBA> indexed_rgba;
    for (const auto& group_pair : color_group_map) {
        const int group_id = group_pair.first;
        const auto& hex_colors = group_pair.second;
        for (size_t idx = 0; idx < hex_colors.size(); ++idx) {
            Slic3r::ColorRGBA decoded;
            if (Slic3r::decode_color(hex_colors[idx], decoded)) {
                Slic3r::RGBA rgba{ decoded[0], decoded[1], decoded[2], decoded[3] };
                indexed_rgba[{ group_id, static_cast<int>(idx) }] = rgba;
            }
        }
    }

    // ObjColorDialog hard-codes single-object / single-volume access. Pick
    // the first model_part volume of the first object; bail otherwise so the
    // caller can fall back to leaving extruder assignment at the object level
    // (commit 6 already handles that).
    Slic3r::ModelObject* model_object = model->objects.front();
    if (!model_object || model_object->volumes.empty())
        return false;

    Slic3r::ModelVolume* volume = nullptr;
    for (auto* v : model_object->volumes) {
        if (v && v->is_model_part()) {
            volume = v;
            break;
        }
    }
    if (!volume)
        return false;

    auto vol_iter = volume_color_data.find(volume->id().id);
    if (vol_iter == volume_color_data.end())
        return false;

    const Slic3r::VolumeColorInfo& vol_info = vol_iter->second;
    const size_t face_count = volume->mesh().its.indices.size();
    if (vol_info.triangle_colors.size() != face_count)
        return false;

    // Build the per-face RGBA list ObjColorDialog expects. The dialog uses
    // one color per face; if a triangle has differing p1/p2/p3 we pick the
    // first vertex's color as the face representative.
    out.input_colors.clear();
    out.input_colors.reserve(face_count);
    bool any_valid = false;
    for (size_t i = 0; i < face_count; ++i) {
        const Slic3r::TriangleColor& binding = vol_info.triangle_colors[i];
        Slic3r::RGBA face_color = Slic3r::UNDEFINE_COLOR;
        if (binding.pid >= 0 && binding.indices[0] >= 0) {
            auto rgba_iter = indexed_rgba.find({ binding.pid, binding.indices[0] });
            if (rgba_iter != indexed_rgba.end()) {
                face_color = rgba_iter->second;
                any_valid = true;
            }
        }
        out.input_colors.push_back(face_color);
    }
    if (!any_valid)
        return false;

    // is_single_color drives the dialog's simple/advanced layout.
    bool single_color = true;
    const Slic3r::RGBA& first = out.input_colors.front();
    for (const auto& c : out.input_colors) {
        if (!Slic3r::color_is_equal(first, c)) {
            single_color = false;
            break;
        }
    }
    out.is_single_color = single_color;
    out.deal_vertex_color = false;
    out.model = model;
    out.input_type = Slic3r::ObjDialogInOut::FormatType::Standard3mf;
    return true;
}
