// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "cache_usage_widget.h"

#include "pvue/cache_text.h"

#include <QLabel>
#include <QVBoxLayout>

namespace pyra::test {

CacheUsageWidget::CacheUsageWidget ( QWidget *parent ) : QWidget( parent )
{
	setAccessibleName( tr( "Tile caches" ) );
	setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
	auto *layout = new QVBoxLayout( this );
	const auto inset = fontMetrics().horizontalAdvance( QLatin1Char( 'M' ) );
	layout->setContentsMargins( inset, 0, inset, 0 );
	const auto add = [this, layout] ( const char *name ) {
		auto *label = new QLabel( this );
		label->setObjectName( QString::fromLatin1( name ) );
		label->setWordWrap( true );
		label->setTextInteractionFlags( Qt::TextSelectableByMouse );
		layout->addWidget( label );
		return label;
	};
	tbf_ = add( "tbfCacheText" );
	pbf_ = add( "pbfCacheText" );
	level_ = add( "levelCacheText" );
	set_usage( {} );
}


void CacheUsageWidget::set_usage ( const CacheUsage &usage )
{
	auto use = pyra::pvue::CacheUse{ PYRA_STAT_UNAVAILABLE };
	use.decoded_bytes = PYRA_STAT_UNAVAILABLE;
	if (usage.image_open && usage.stats)
		use = pyra::pvue::cache_use_of( *usage.stats, usage.options.compressed_cache_bytes,
			usage.options.decoded_cache_bytes );
	const auto show = [] ( QLabel *label, const char *name, const pyra::pvue::CacheRow &row, bool compressed ) {
		label->setText( QStringLiteral( "%1: %2" ).arg( QLatin1String( name ),
			QString::fromStdString( pyra::pvue::cache_text( row ) ) ) );
		label->setToolTip( QString::fromStdString( pyra::pvue::cache_title( row, compressed ) ) );
		label->setAccessibleDescription( label->text() );
	};
	show( tbf_, "TBF", pyra::pvue::compressed_row( use ), true );
	show( pbf_, "PBF", pyra::pvue::decoded_row( use ), false );
	auto level = pyra::pvue::LevelUse{};
	const auto per_level = usage.image_open && usage.occupancy && pyra::pvue::level_use_of( *usage.occupancy, &level );
	level_->setText( per_level ? QString::fromStdString( pyra::pvue::level_text( level ) ) : QString{} );
	level_->setAccessibleDescription( level_->text() );
	level_->setVisible( per_level );
}

} // namespace pyra::test
