// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

// The contrast a viewer applies to a view: its values, what the Low, High and
// Gamma controls do, Auto, and the texts of the viewers' tools (contrast, slide
// label, pixel value). ViewD uses them directly; ViewW's page receives the texts
// and bounds as contrast_json() and moves its controls by the JS twin in
// web/pvue_view.js (Pvue.contrastRules). tests/vectors/contrast.txt holds the
// cases both test suites check. The pixels are made by view_compose, through
// plane_display's window. No C API calls here, only its types.

#include "plane_display.h"

#include <pyra/pyra.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pyra::pvue {

// Low and high are fractions of a plane's full range, so that one setting fits
// planes of any depth and the three channels of a colour composite. The default
// shows the full range: exactly the picture without contrast.
struct Contrast {
	double low = 0;
	double high = 1;
	double gamma = 1;

	bool operator== ( const Contrast & ) const = default;
	bool neutral () const { return *this == Contrast{}; }
};


// Positions of the Low and High controls where they read in percent.
inline constexpr auto kContrastPercentSteps = 1000;
// Gamma is 10^(step / kContrastGammaScale), step within +-kContrastGammaSteps:
// 0.2 to 5, with 1 in the middle.
inline constexpr auto kContrastGammaSteps = 70;
inline constexpr auto kContrastGammaScale = 100.0;
// The gammas a dragged control sticks at, from this many steps away. The step
// nearest to each gives it exactly, however the control was moved.
inline constexpr auto kContrastGammaStops = std::array{ 0.45, 1.0, 1 / 0.45 };
inline constexpr auto kContrastGammaStickSteps = 4;
// The share of the samples Auto leaves out at each end: a hot pixel or a speck of
// dust does not set the window.
inline constexpr auto kAutoContrastTail = 0.001;
// How long the contrast rests before the overview is rendered with it.
inline constexpr auto kContrastOverviewDelayMs = 250;


// How the Low and High controls of a view read: positions 0..steps are sample
// values, or percent of the range in tenths.
struct ContrastScale {
	int steps = kContrastPercentSteps;
	bool percent = true;
};

// Sample values for an integer plane; percent for a colour composite, whose
// channels may differ in range, and for float samples.
ContrastScale contrast_scale ( pyra_pixel_format format, double range, bool composite );


// The control position of a fraction, and a contrast with one control moved.
// Low stays at least one step under High: the moved control stops there.
int contrast_step ( double fraction, int steps );
Contrast contrast_with_low ( Contrast contrast, int step, int steps );
Contrast contrast_with_high ( Contrast contrast, int step, int steps );
int gamma_step ( double gamma );
// `dragged`: by the pointer, so it sticks at the stops. Keys, the wheel and page
// steps pass them: a single step would never leave one.
Contrast contrast_with_gamma ( Contrast contrast, int step, bool dragged );

// "1874", or "45.8 %".
std::string contrast_text ( int step, const ContrastScale &scale );
std::string gamma_text ( double gamma );


// A contrast a request may ask for: finite, 0 <= low < high <= 1, gamma within
// the control's range.
bool contrast_valid ( const Contrast &contrast );

// The window of samples ranging 0..range under a contrast.
DisplayWindow contrast_window ( const Contrast &contrast, double range );


// Auto: gathers samples as shares of their planes' ranges, whatever the format,
// then spans what is left once kAutoContrastTail is dropped at each end.
class AutoContrast {
public:
// Pixels [x0, x1) x [y0, y1) of a raster, every component alike.
	void add ( const unsigned char *source, const pyra_image_layout &layout, double range, uint32_t x0, uint32_t y0,
		uint32_t x1, uint32_t y1 );
// On whole control steps, gamma kept; false without samples.
	bool result ( int steps, Contrast *contrast ) const;

private:
	std::vector<uint64_t> bins_;
	uint64_t count_ = 0;
};


// Every text of the viewers' tools; view_text_key names it in contrast_json()
// and the vectors.
enum class ViewText {
	Contrast,
	Low,
	High,
	Gamma,
	Auto,
	Reset,
	LowHint,
	HighHint,
	GammaHint,
	AutoHint,
	ResetHint,
	AutoUnavailable,
	Label,
	Macro,
	PixelHint,
	Count
};

const char *view_text_key ( ViewText text );
const char *view_text ( ViewText text );


// The texts and bounds a browser page builds its controls from:
// {"texts":{...},"gamma_steps":70,"gamma_scale":100,"gamma_stops":[0.45,...],
// "gamma_stick_steps":4,"overview_delay_ms":250}.
std::string contrast_json ();

} // namespace pyra::pvue
