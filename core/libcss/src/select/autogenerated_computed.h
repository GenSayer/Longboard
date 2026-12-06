/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2017 The NetSurf Project
 */

#ifndef CSS_COMPUTED_COMPUTED_H_
#define CSS_COMPUTED_COMPUTED_H_

#include "select/calc.h"

typedef union {
	css_fixed value;
	lwc_string *calc;
} css_fixed_or_calc;


struct css_computed_style_i {
/*
 * Property                       Size (bits)     Size (bytes)
 * ---                            ---             ---
 * align_content                    3             
 * align_items                      3             
 * align_self                       3             
 * appearance                       2             
 * aspect_ratio                     2               4
 * background_attachment            2             
 * background_clip                  3             
 * background_color                 2               4
 * background_image                 2             sizeof(ptr)
 * background_origin                2             
 * background_position              1 + 10          8
 * background_repeat                3             
 * background_size                  3 + 10          8
 * border_bottom_color              2               4
 * border_bottom_left_radius        1 + 5           4
 * border_bottom_right_radius       1 + 5           4
 * border_bottom_style              4             
 * border_bottom_width              3 + 5           4
 * border_collapse                  2             
 * border_left_color                2               4
 * border_left_style                4             
 * border_left_width                3 + 5           4
 * border_right_color               2               4
 * border_right_style               4             
 * border_right_width               3 + 5           4
 * border_spacing                   1 + 10          8
 * border_top_color                 2               4
 * border_top_left_radius           1 + 5           4
 * border_top_right_radius          1 + 5           4
 * border_top_style                 4             
 * border_top_width                 3 + 5           4
 * bottom                           2 + 5           4
 * box_shadow                       2             sizeof(ptr)
 * box_sizing                       2             
 * break_after                      4             
 * break_before                     4             
 * break_inside                     4             
 * caption_side                     2             
 * clear                            3             
 * clip                             6 + 20         16
 * color                            1               4
 * column_count                     2               4
 * column_fill                      2             
 * column_gap                       3 + 5           4
 * column_rule_color                2               4
 * column_rule_style                4             
 * column_rule_width                3 + 5           4
 * column_span                      2             
 * column_width                     2 + 5           4
 * direction                        2             
 * display                          5             
 * empty_cells                      2             
 * fill_opacity                     1               4
 * filter                           2             sizeof(ptr)
 * flex_basis                       2 + 5           4
 * flex_direction                   3             
 * flex_grow                        1               4
 * flex_shrink                      1               4
 * flex_wrap                        2             
 * float                            2             
 * font_size                        4 + 5           4
 * font_style                       2             
 * font_variant                     2             
 * font_weight                      4             
 * grid_area                        2             sizeof(ptr)
 * grid_auto_columns                2             sizeof(ptr)
 * grid_auto_flow                   3             
 * grid_auto_rows                   2             sizeof(ptr)
 * grid_column_end                  2               4
 * grid_column_start                2               4
 * grid_row_end                     2               4
 * grid_row_start                   2               4
 * grid_template_areas              2             sizeof(ptr)
 * grid_template_columns            2             sizeof(ptr)
 * grid_template_rows               2             sizeof(ptr)
 * height                           2 + 5           4
 * justify_content                  3             
 * justify_items                    3             
 * justify_self                     3             
 * left                             2 + 5           4
 * letter_spacing                   2 + 5           4
 * line_clamp                       2               4
 * line_height                      2 + 5           4
 * list_style_image                 1             sizeof(ptr)
 * list_style_position              2             
 * list_style_type                  6             
 * margin_bottom                    2 + 5           4
 * margin_left                      2 + 5           4
 * margin_right                     2 + 5           4
 * margin_top                       2 + 5           4
 * mask_image                       2             sizeof(ptr)
 * max_height                       2 + 5           4
 * max_width                        2 + 5           4
 * min_height                       2 + 5           4
 * min_width                        2 + 5           4
 * object_fit                       3             
 * object_position                  1 + 10          8
 * opacity                          1               4
 * order                            1               4
 * orphans                          1               4
 * outline_color                    2               4
 * outline_offset                   1 + 5           4
 * outline_style                    4             
 * outline_width                    3 + 5           4
 * overflow_wrap                    2             
 * overflow_x                       3             
 * overflow_y                       3             
 * padding_bottom                   1 + 5           4
 * padding_left                     1 + 5           4
 * padding_right                    1 + 5           4
 * padding_top                      1 + 5           4
 * page_break_after                 3             
 * page_break_before                3             
 * page_break_inside                2             
 * pointer_events                   2             
 * position                         3             
 * right                            2 + 5           4
 * rotate                           2             sizeof(ptr)
 * row_gap                          3 + 5           4
 * scale                            2             sizeof(ptr)
 * stroke_opacity                   1               4
 * table_layout                     2             
 * text_align                       4             
 * text_decoration                  5             
 * text_decoration_color            2               4
 * text_decoration_style            3             
 * text_decoration_thickness        2 + 5           4
 * text_indent                      1 + 5           4
 * text_overflow                    2             
 * text_shadow                      2             sizeof(ptr)
 * text_transform                   3             
 * text_underline_offset            2 + 5           4
 * top                              2 + 5           4
 * transform                        2             sizeof(ptr)
 * transform_origin                 2             sizeof(ptr)
 * translate                        2             sizeof(ptr)
 * unicode_bidi                     2             
 * vertical_align                   4 + 5           4
 * visibility                       2             
 * white_space                      3             
 * widows                           1               4
 * width                            3 + 5           4
 * word_break                       2             
 * word_spacing                     2 + 5           4
 * writing_mode                     2             
 * z_index                          2               4
 * 
 * Encode content as an array of content items, terminated with a blank entry.
 * 
 * content                          2             sizeof(ptr)
 * 
 * Encode counter_increment as an array of name, value pairs, terminated with a
 * blank entry.
 * 
 * counter_increment                1             sizeof(ptr)
 * 
 * Encode counter_reset as an array of name, value pairs, terminated with a
 * blank entry.
 * 
 * counter_reset                    1             sizeof(ptr)
 * 
 * Encode cursor uri(s) as an array of string objects, terminated with a blank
 * entry
 * 
 * cursor                           5             sizeof(ptr)
 * 
 * Encode font family as an array of string objects, terminated with a blank
 * entry.
 * 
 * font_family                      3             sizeof(ptr)
 * 
 * Encode quotes as an array of string objects, terminated with a blank entry.
 * 
 * quotes                           1             sizeof(ptr)
 * 
 * ---                            ---             ---
 *                                617 bits        312 + 23sizeof(ptr) bytes
 *                                ===================
 *                                390 + 23sizeof(ptr) bytes
 * 
 * Bit allocations:
 * 
 * 0  bbbbbbbbbbbbbooooooooooowwwwwwww
 * background_size; object_position; width
 * 
 * 1  ccccccccoooooooobbbbbbbbrrrrrrrr
 * column_rule_width; column_gap; border_top_width; border_right_width
 * 
 * 2  fffffffffrrrrrrrroooooooowwwwwww
 * font_size; row_gap; outline_width; word_spacing
 * 
 * 3  cccccccccccccccccccccccccctttttt
 * clip; text_indent
 * 
 * 4  tttttttrrrrrrrmmmmmmmiiiiiiieeee
 * text_decoration_thickness; right; min_width; min_height; text_align
 * 
 * 5  mmmmmmmaaaaaaarrrrrrrgggggggoooo
 * max_width; max_height; margin_top; margin_right; outline_style
 * 
 * 6  mmmmmmmaaaaaaallllllleeeeeeeffff
 * margin_left; margin_bottom; line_height; letter_spacing; font_weight
 * 
 * 7  lllllllhhhhhhhfffffffcccccccoooo
 * left; height; flex_basis; column_width; column_rule_style
 * 
 * 8  bbbbbbtttttdddddcccccrrrreeeewww
 * border_bottom_left_radius; text_decoration; display; cursor; break_inside;
 * break_before; white_space
 * 
 * 9  bbbboooorrrrddddeeeetttxxxpppaaa
 * break_after; border_top_style; border_right_style; border_left_style;
 * border_bottom_style; text_transform; text_decoration_style; position;
 * page_break_before
 * 
 * 10 bbbbbbbboooooooottttttteeeeeeezz
 * border_left_width; border_bottom_width; top; text_underline_offset; z_index
 * 
 * 11 oooooollllllbbbbbbrrrrrrddddddww
 * outline_offset; list_style_type; border_top_right_radius;
 * border_top_left_radius; border_bottom_right_radius; writing_mode
 * 
 * 12 pppooovvvbbbjjjuuusssgggffflllww
 * page_break_after; overflow_y; overflow_x; object_fit; justify_self;
 * justify_items; justify_content; grid_auto_flow; font_family; flex_direction;
 * word_break
 * 
 * 13 cccbbbaaallliiigggvvuuttrrnneexx
 * clear; background_repeat; background_clip; align_self; align_items;
 * align_content; visibility; unicode_bidi; translate; transform_origin;
 * transform; text_shadow; text_overflow
 * 
 * 14 ttaassrrppggoouummlliiddeeGGwwnn
 * text_decoration_color; table_layout; scale; rotate; pointer_events;
 * page_break_inside; overflow_wrap; outline_color; mask_image;
 * list_style_position; line_clamp; grid_template_rows; grid_template_columns;
 * grid_template_areas; grid_row_start; grid_row_end
 * 
 * 15 ggrriiddaaffoolleettmmccnnuuCCOO
 * grid_column_start; grid_column_end; grid_auto_rows; grid_auto_columns;
 * grid_area; font_variant; font_style; float; flex_wrap; filter; empty_cells;
 * direction; content; column_span; column_rule_color; column_fill
 * 
 * 16 bbbbbbbbbbbaaaaaaaaaaavvvvvvvvvw
 * border_spacing; background_position; vertical_align; widows
 * 
 * 17 bbbbbbbppppppaaaaaaddddddiiiiiis
 * bottom; padding_top; padding_right; padding_left; padding_bottom;
 * stroke_opacity
 * 
 * 18 ccaabboorrddeellttkkgguunnssppqh
 * column_count; caption_side; box_sizing; box_shadow; border_top_color;
 * border_right_color; border_left_color; border_collapse; border_bottom_color;
 * background_origin; background_image; background_color;
 * background_attachment; aspect_ratio; appearance; quotes; orphans
 * 
 * 19 oplfeicur.......................
 * order; opacity; list_style_image; flex_shrink; flex_grow; fill_opacity;
 * counter_reset; counter_increment; color
 */
	uint32_t bits[20];

	css_fixed aspect_ratio;
	css_color background_color;
	lwc_string *background_image;
	css_fixed background_position_a;
	css_fixed background_position_b;
	css_fixed background_size_a;
	css_fixed background_size_b;
	css_color border_bottom_color;
	css_fixed border_bottom_left_radius;
	css_fixed border_bottom_right_radius;
	css_fixed border_bottom_width;
	css_color border_left_color;
	css_fixed border_left_width;
	css_color border_right_color;
	css_fixed border_right_width;
	css_fixed border_spacing_a;
	css_fixed border_spacing_b;
	css_color border_top_color;
	css_fixed border_top_left_radius;
	css_fixed border_top_right_radius;
	css_fixed border_top_width;
	css_fixed_or_calc bottom;
	lwc_string *box_shadow;
	css_fixed clip_a;
	css_fixed clip_b;
	css_fixed clip_c;
	css_fixed clip_d;
	css_color color;
	int32_t column_count;
	css_fixed column_gap;
	css_color column_rule_color;
	css_fixed column_rule_width;
	css_fixed column_width;
	css_fixed fill_opacity;
	lwc_string *filter;
	css_fixed_or_calc flex_basis;
	css_fixed flex_grow;
	css_fixed flex_shrink;
	css_fixed font_size;
	lwc_string *grid_area;
	lwc_string *grid_auto_columns;
	lwc_string *grid_auto_rows;
	int32_t grid_column_end;
	int32_t grid_column_start;
	int32_t grid_row_end;
	int32_t grid_row_start;
	lwc_string *grid_template_areas;
	lwc_string *grid_template_columns;
	lwc_string *grid_template_rows;
	css_fixed_or_calc height;
	css_fixed_or_calc left;
	css_fixed letter_spacing;
	int32_t line_clamp;
	css_fixed line_height;
	lwc_string *list_style_image;
	css_fixed_or_calc margin_bottom;
	css_fixed_or_calc margin_left;
	css_fixed_or_calc margin_right;
	css_fixed_or_calc margin_top;
	lwc_string *mask_image;
	css_fixed_or_calc max_height;
	css_fixed_or_calc max_width;
	css_fixed_or_calc min_height;
	css_fixed_or_calc min_width;
	css_fixed object_position_a;
	css_fixed object_position_b;
	css_fixed opacity;
	int32_t order;
	int32_t orphans;
	css_color outline_color;
	css_fixed outline_offset;
	css_fixed outline_width;
	css_fixed_or_calc padding_bottom;
	css_fixed_or_calc padding_left;
	css_fixed_or_calc padding_right;
	css_fixed_or_calc padding_top;
	css_fixed_or_calc right;
	lwc_string *rotate;
	css_fixed row_gap;
	lwc_string *scale;
	css_fixed stroke_opacity;
	css_color text_decoration_color;
	css_fixed text_decoration_thickness;
	css_fixed text_indent;
	lwc_string *text_shadow;
	css_fixed text_underline_offset;
	css_fixed_or_calc top;
	lwc_string *transform;
	lwc_string *transform_origin;
	lwc_string *translate;
	css_fixed vertical_align;
	int32_t widows;
	css_fixed_or_calc width;
	css_fixed word_spacing;
	int32_t z_index;
};

struct css_computed_style {
	struct css_computed_style_i i;

	css_computed_content_item *content;
	css_computed_counter *counter_increment;
	css_computed_counter *counter_reset;
	lwc_string **cursor;
	lwc_string **font_family;
	lwc_string **quotes;

	struct css_computed_style *next;
	uint32_t count;
	uint32_t bin;
	css_calculator *calc;
};

#endif
