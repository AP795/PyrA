// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#pragma once

#include "render_evaluator.h"

#include <QWidget>

class QLabel;

namespace pyra::test {

// The open slide's caches as ViewW's Caches panel shows them (Pvue's
// cache_text): a TBF row and a PBF row, plus, in per-level topology, the level
// of the last view render (level_text).
class CacheUsageWidget : public QWidget {
	Q_OBJECT
public:
	explicit CacheUsageWidget ( QWidget *parent = nullptr );
	void set_usage ( const CacheUsage &usage );

private:
	QLabel *tbf_ = nullptr;
	QLabel *pbf_ = nullptr;
	QLabel *level_ = nullptr;
};

} // namespace pyra::test
