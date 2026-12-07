#include "engines/mugen/MugenControls.h"

#include <QCoreApplication>

#include <cstring>

namespace OFS::Mugen {

namespace {

struct FieldTip
{
    const char* id;
    const char* tip;
};

// clang-format off
const FieldTip kFieldTips[] = {
    {"anim_sel", QT_TRANSLATE_NOOP("Controls", "The animation shown and edited")},
    {"anim_number", QT_TRANSLATE_NOOP("Controls", "The animation's action number, which ChangeAnim and the states use")},
    {"anim_name", QT_TRANSLATE_NOOP("Controls", "The comment line above the animation, used as its name")},
    {"anim_frame_sel", QT_TRANSLATE_NOOP("Controls", "The frame shown and edited")},
    {"anim_frame_grp", QT_TRANSLATE_NOOP("Controls", "Group of the frame's sprite. -1 shows no sprite")},
    {"anim_frame_num", QT_TRANSLATE_NOOP("Controls", "Number of the frame's sprite in its group")},
    {"anim_frame_time", QT_TRANSLATE_NOOP("Controls", "How long the frame shows, in ticks (60 make a second). -1 keeps it forever")},
    {"anim_frame_xaxis", QT_TRANSLATE_NOOP("Controls", "Moves the sprite left or right from the axis, in pixels")},
    {"anim_frame_yaxis", QT_TRANSLATE_NOOP("Controls", "Moves the sprite up or down from the axis, in pixels")},
    {"anim_frame_flip", QT_TRANSLATE_NOOP("Controls", "Flips the sprite left to right, top to bottom, or both")},
    {"anim_frame_trans", QT_TRANSLATE_NOOP("Controls", "How the sprite mixes with what is behind it")},
    {"anim_frame_transsrc", QT_TRANSLATE_NOOP("Controls", "How much of the sprite shows, from 0 to 256")},
    {"anim_frame_transdst", QT_TRANSLATE_NOOP("Controls", "How much of what is behind the sprite stays, from 0 to 256")},
    {"anim_frame_xscale", QT_TRANSLATE_NOOP("Controls", "Width of the sprite, where 1 is its own size")},
    {"anim_frame_yscale", QT_TRANSLATE_NOOP("Controls", "Height of the sprite, where 1 is its own size")},
    {"anim_frame_angle", QT_TRANSLATE_NOOP("Controls", "Turns the sprite, in degrees")},
    {"anim_onion_sel", QT_TRANSLATE_NOOP("Controls", "The animation the onion skin frame comes from")},
    {"anim_onion_framesel", QT_TRANSLATE_NOOP("Controls", "The frame shown faintly behind the current one")},
    {"bgs_sel", QT_TRANSLATE_NOOP("Controls", "The background element shown and edited")},
    {"bgs_name", QT_TRANSLATE_NOOP("Controls", "Name of the element, after BG in its section")},
    {"bgs_type", QT_TRANSLATE_NOOP("Controls", "A still sprite, an animation, a parallax floor or a dummy that only moves")},
    {"bgs_id", QT_TRANSLATE_NOOP("Controls", "Number the background controllers use to find the element")},
    {"bgs_layer", QT_TRANSLATE_NOOP("Controls", "0 draws the element behind the players, 1 in front of them")},
    {"bgs_spr_grp", QT_TRANSLATE_NOOP("Controls", "Group of the element's sprite")},
    {"bgs_spr_num", QT_TRANSLATE_NOOP("Controls", "Number of the element's sprite in its group")},
    {"bgs_anim_no", QT_TRANSLATE_NOOP("Controls", "The action the element plays, for animated elements")},
    {"bgs_start_x", QT_TRANSLATE_NOOP("Controls", "Where the element starts, left or right of the stage's center")},
    {"bgs_start_y", QT_TRANSLATE_NOOP("Controls", "Where the element starts, up or down from the top of the screen")},
    {"bgs_delta_x", QT_TRANSLATE_NOOP("Controls", "How much the element moves when the camera moves sideways. 1 moves with the camera, 0 stays in place")},
    {"bgs_delta_y", QT_TRANSLATE_NOOP("Controls", "How much the element moves when the camera moves up or down")},
    {"bgs_velocity_x", QT_TRANSLATE_NOOP("Controls", "Pixels the element moves sideways on its own each tick")},
    {"bgs_velocity_y", QT_TRANSLATE_NOOP("Controls", "Pixels the element moves up or down on its own each tick")},
    {"bgs_tile_x", QT_TRANSLATE_NOOP("Controls", "Copies side by side: 0 for one, 1 to fill the stage, more for that many")},
    {"bgs_tile_y", QT_TRANSLATE_NOOP("Controls", "Copies one above the other: 0 for one, 1 to fill the stage, more for that many")},
    {"bgs_tile_spacing_x", QT_TRANSLATE_NOOP("Controls", "Pixels between the copies side by side")},
    {"bgs_tile_spacing_y", QT_TRANSLATE_NOOP("Controls", "Pixels between the copies one above the other")},
    {"bgs_trans", QT_TRANSLATE_NOOP("Controls", "How the element mixes with what is behind it")},
    {"bgs_transsrc", QT_TRANSLATE_NOOP("Controls", "How much of the element shows, from 0 to 256")},
    {"bgs_transdst", QT_TRANSLATE_NOOP("Controls", "How much of what is behind the element stays, from 0 to 256")},
    {"bgs_window_mode", QT_TRANSLATE_NOOP("Controls", "Whether the element is drawn only inside a window, and how the window is placed")},
    {"bgs_window_left", QT_TRANSLATE_NOOP("Controls", "Left edge of the window the element shows in")},
    {"bgs_window_top", QT_TRANSLATE_NOOP("Controls", "Top edge of the window the element shows in")},
    {"bgs_window_right", QT_TRANSLATE_NOOP("Controls", "Right edge of the window the element shows in")},
    {"bgs_window_bottom", QT_TRANSLATE_NOOP("Controls", "Bottom edge of the window the element shows in")},
    {"bgs_window_delta_x", QT_TRANSLATE_NOOP("Controls", "How much the window moves when the camera moves sideways")},
    {"bgs_window_delta_y", QT_TRANSLATE_NOOP("Controls", "How much the window moves when the camera moves up or down")},
    {"bgs_parallax_mode", QT_TRANSLATE_NOOP("Controls", "Whether the parallax floor is set with widths or with an x scale")},
    {"bgs_parallax_top", QT_TRANSLATE_NOOP("Controls", "Width or scale of the parallax floor at its top edge")},
    {"bgs_parallax_bottom", QT_TRANSLATE_NOOP("Controls", "Width or scale of the parallax floor at its bottom edge")},
    {"bgs_y_scale_start", QT_TRANSLATE_NOOP("Controls", "Height of the parallax floor when the camera is at its lowest")},
    {"bgs_y_scale_delta", QT_TRANSLATE_NOOP("Controls", "How much the parallax floor's height changes for each pixel the camera rises")},
    {"bgs_scale_start_x", QT_TRANSLATE_NOOP("Controls", "Width of the element at the camera's starting place, where 1 is its own size")},
    {"bgs_scale_start_y", QT_TRANSLATE_NOOP("Controls", "Height of the element at the camera's starting place, where 1 is its own size")},
    {"bgs_scale_delta_x", QT_TRANSLATE_NOOP("Controls", "How much the element's width changes as the camera moves")},
    {"bgs_scale_delta_y", QT_TRANSLATE_NOOP("Controls", "How much the element's height changes as the camera moves")},
    {"bgs_sin_x_ampl", QT_TRANSLATE_NOOP("Controls", "How far the element swings left and right, in pixels")},
    {"bgs_sin_x_period", QT_TRANSLATE_NOOP("Controls", "Ticks one swing left and right takes")},
    {"bgs_sin_x_offset", QT_TRANSLATE_NOOP("Controls", "Where in the swing the element starts")},
    {"bgs_sin_y_ampl", QT_TRANSLATE_NOOP("Controls", "How far the element swings up and down, in pixels")},
    {"bgs_sin_y_period", QT_TRANSLATE_NOOP("Controls", "Ticks one swing up and down takes")},
    {"bgs_sin_y_offset", QT_TRANSLATE_NOOP("Controls", "Where in the swing the element starts")},
    {"bgctrls_def_sel", QT_TRANSLATE_NOOP("Controls", "The controller group shown and edited")},
    {"bgctrls_def_name", QT_TRANSLATE_NOOP("Controls", "Name of the controller group")},
    {"bgctrls_def_loop", QT_TRANSLATE_NOOP("Controls", "Ticks after which the group starts over. -1 never starts over")},
    {"bgctrls_def_id_1", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_2", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_3", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_4", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_5", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_6", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_7", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_8", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_9", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_def_id_10", QT_TRANSLATE_NOOP("Controls", "ID of an element the group's controllers work on")},
    {"bgctrls_sel", QT_TRANSLATE_NOOP("Controls", "The controller shown and edited")},
    {"bgctrls_name", QT_TRANSLATE_NOOP("Controls", "Name of the controller")},
    {"bgctrls_type", QT_TRANSLATE_NOOP("Controls", "What the controller does to its elements")},
    {"bgctrls_start_time", QT_TRANSLATE_NOOP("Controls", "Tick of the group's timer at which the controller starts")},
    {"bgctrls_end_time", QT_TRANSLATE_NOOP("Controls", "Tick of the group's timer at which the controller stops")},
    {"bgctrls_loop_time", QT_TRANSLATE_NOOP("Controls", "Ticks after which the controller's own timer starts over. -1 never starts over")},
    {"bgctrls_x", QT_TRANSLATE_NOOP("Controls", "Sideways value: a position, a speed or a step, depending on the controller")},
    {"bgctrls_y", QT_TRANSLATE_NOOP("Controls", "Up and down value: a position, a speed or a step, depending on the controller")},
    {"bgctrls_anim_no", QT_TRANSLATE_NOOP("Controls", "The action the elements change to")},
    {"bgctrls_ampl", QT_TRANSLATE_NOOP("Controls", "How far the elements swing, in pixels")},
    {"bgctrls_period", QT_TRANSLATE_NOOP("Controls", "Ticks one swing takes")},
    {"bgctrls_offset", QT_TRANSLATE_NOOP("Controls", "Where in the swing the elements start")},
    {"spr_sel", QT_TRANSLATE_NOOP("Controls", "The sprite shown and edited")},
    {"spr_grp", QT_TRANSLATE_NOOP("Controls", "Group of the sprite. Animations and the code refer to sprites by group and number")},
    {"spr_num", QT_TRANSLATE_NOOP("Controls", "Number of the sprite in its group")},
    {"spr_xaxis", QT_TRANSLATE_NOOP("Controls", "Horizontal place of the axis, the point the game puts on the character's position")},
    {"spr_yaxis", QT_TRANSLATE_NOOP("Controls", "Vertical place of the axis, usually at the feet")},
    {"spr_name", QT_TRANSLATE_NOOP("Controls", "Name of the sprite's image file, kept in the sprite file")},
    {"spr_onion_sel", QT_TRANSLATE_NOOP("Controls", "The sprite shown faintly behind the current one")},
    {"spr_layers_blendmode", QT_TRANSLATE_NOOP("Controls", "How the layer mixes with the layers under it")},
    {"spr_layers_opacity", QT_TRANSLATE_NOOP("Controls", "How solid the layer is, from 0 to 100")},
    {"spr_layers_list", QT_TRANSLATE_NOOP("Controls", "The layers of the image, the top one first")},
    {"pal_sel", QT_TRANSLATE_NOOP("Controls", "The palette shown and edited")},
    {"pal_grp", QT_TRANSLATE_NOOP("Controls", "Group of the palette")},
    {"pal_num", QT_TRANSLATE_NOOP("Controls", "Number of the palette in its group")},
    {"snd_sel", QT_TRANSLATE_NOOP("Controls", "The sound shown and edited")},
    {"snd_grp", QT_TRANSLATE_NOOP("Controls", "Group of the sound. PlaySnd and HitDef use group and number")},
    {"snd_num", QT_TRANSLATE_NOOP("Controls", "Number of the sound in its group")},
    {"snd_sel_start", QT_TRANSLATE_NOOP("Controls", "First sample of the selection")},
    {"snd_sel_end", QT_TRANSLATE_NOOP("Controls", "Last sample of the selection")},
    {"snd_curr_sample", QT_TRANSLATE_NOOP("Controls", "The sample under the playback cursor")},
    {"thumb_grp_list", QT_TRANSLATE_NOOP("Controls", "The sprite group the thumbnails come from")},
    {"thumb_view", QT_TRANSLATE_NOOP("Controls", "Sprites to add to an animation. Pick some, then use the buttons below")},
    {"emul_engine", QT_TRANSLATE_NOOP("Controls", "The M.U.G.E.N folder whose fight data and common states the emulator uses")},
    {"emul_match_mode", QT_TRANSLATE_NOOP("Controls", "A normal match, or training with a dummy you set up below")},
    {"emul_enemy", QT_TRANSLATE_NOOP("Controls", "Who the character fights: itself or a random character")},
    {"emul_rounds", QT_TRANSLATE_NOOP("Controls", "Rounds a player has to win. 0 uses the engine's fight.def")},
    {"emul_time", QT_TRANSLATE_NOOP("Controls", "Time of a round, in counts. 0 uses the engine's setting and -1 means no time limit")},
    {"emul_ai_level", QT_TRANSLATE_NOOP("Controls", "How hard the computer plays, from 1 to 8")},
    {"emul_explod_mode", QT_TRANSLATE_NOOP("Controls", "Which engine version's rules the Explods follow")},
    {"emul_screen", QT_TRANSLATE_NOOP("Controls", "The screen the emulator shows")},
    {"emul_dummy_ctrl", QT_TRANSLATE_NOOP("Controls", "Who controls the training dummy")},
    {"emul_dummy_mode", QT_TRANSLATE_NOOP("Controls", "What the training dummy keeps doing")},
    {"emul_guard_mode", QT_TRANSLATE_NOOP("Controls", "Whether the training dummy guards")},
    {"emul_distance", QT_TRANSLATE_NOOP("Controls", "How far apart the players start in training")},
    {"emul_button_jam", QT_TRANSLATE_NOOP("Controls", "A button the training dummy keeps pressing")},
};
// clang-format on

} // namespace

const char* mugenFieldTip(const char* id)
{
    for (const FieldTip& tip : kFieldTips) {
        if (std::strcmp(tip.id, id) == 0)
            return tip.tip;
    }
    return nullptr;
}

} // namespace OFS::Mugen
