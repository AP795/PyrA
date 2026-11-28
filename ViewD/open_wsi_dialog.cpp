// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "open_wsi_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace pyra::test {

OpenWsiDialog::OpenWsiDialog ( const QString &directory, const QString &path,
	const pyra_context_options &options, QWidget *parent )
	: QDialog( parent ), options_( options )
{
	setWindowTitle( tr( "Open WSI" ) );
	auto *layout = new QVBoxLayout( this );
	auto *form = new QFormLayout;
	auto *file_row = new QHBoxLayout;
	path_ = new QLineEdit( path, this );
	path_->setObjectName( QStringLiteral( "wsiPath" ) );
	path_->setAccessibleName( tr( "WSI or gallery file" ) );
	auto *browse = new QPushButton( tr( "Browse…" ), this );
	browse->setAutoDefault( false );
	file_row->addWidget( path_, 1 );
	file_row->addWidget( browse );
	form->addRow( tr( "Image file:" ), file_row );
	backend_ = new QComboBox( this );
	backend_->setObjectName( QStringLiteral( "readerBackend" ) );
	for (const auto backend : { PYRA_BACKEND_NATIVE, PYRA_BACKEND_OPENSLIDE }) {
		auto info = pyra_backend_info{ sizeof( pyra_backend_info ), 0, nullptr, nullptr };
		if (pyra_get_backend_info( backend, &info, nullptr ) == PYRA_OK && info.available)
			backend_->addItem( QString::fromUtf8( info.name ), uint32_t( backend ) );
	}
	backend_->setCurrentIndex( std::max( 0, backend_->findData( options.backend ) ) );
	form->addRow( tr( "&Reader:" ), backend_ );
	threads_ = new QSpinBox( this );
	threads_->setObjectName( QStringLiteral( "decodeThreads" ) );
	threads_->setRange( 1, std::numeric_limits<int>::max() );
	threads_->setValue( int( options.decode_threads ) );
	form->addRow( tr( "&Decoder threads:" ), threads_ );
	layout->addLayout( form );
	policy_ = new QLabel( this );
	policy_->setWordWrap( true );
	layout->addWidget( policy_ );
	auto *buttons = new QDialogButtonBox( QDialogButtonBox::Open | QDialogButtonBox::Cancel, this );
	layout->addWidget( buttons );
	const auto enable_open = [this, buttons] {
		buttons->button( QDialogButtonBox::Open )->setEnabled( !path_->text().trimmed().isEmpty() );
	};
	connect( path_, &QLineEdit::textChanged, this, enable_open );
	connect( backend_, &QComboBox::currentIndexChanged, this, [this] { update_backend(); } );
	connect( buttons, &QDialogButtonBox::accepted, this, &QDialog::accept );
	connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );
	connect( browse, &QPushButton::clicked, this, [this, directory] {
		const auto selected = QFileDialog::getOpenFileName( this, tr( "Choose WSI or image" ),
			path_->text().isEmpty() ? directory : path_->text(),
			tr( "Images (*.svs *.ndpi *.bif *.ptf *.glr *.dcm *.czi *.zyp *.mrxs *.scn *.vms *.vmu *.svslide *.avs);;Galleries (*.glr);;All files (*)" ) );
		if (!selected.isEmpty())
			path_->setText( selected );
	} );
	enable_open();
	update_backend();
}


QString OpenWsiDialog::path () const
{
	return path_->text();
}


pyra_context_options OpenWsiDialog::options () const
{
	auto options = options_;
	options.backend = backend_->currentData().toUInt();
	options.decode_threads = uint32_t( threads_->value() );
	return options;
}


void OpenWsiDialog::update_backend ()
{
	const auto native = backend_->currentData().toUInt() == PYRA_BACKEND_NATIVE;
	policy_->setText( native ? tr( "The cache sizes and type are in Settings (the gear). A gallery member is one tile: "
		"TBF must fit a member file, and a positive PBF must fit a decoded member." ) :
		tr( "OpenSlide uses the PBF size from Settings, and decoder threads read row bands of each view concurrently." ) );
}

} // namespace pyra::test
