// PyrA Project, Git ap795/PyrA
// Copyright (c) 2026 Alexandre Papine
// SPDX-License-Identifier: MIT

#include "viewer_settings.h"

#include "pvue/settings.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace pyra::test {
namespace {

constexpr auto kConfigFile = "pyra_gui_test.cfg";
constexpr auto kStatusFile = "pyra_gui_test.sts";
constexpr auto kImagePath = "image-path";
constexpr auto kLastImage = "last-image";
constexpr auto kRecording = "recording";
constexpr auto kViewHalo = "view-halo";
constexpr auto kSlideReport = "slide-report";
constexpr auto kApplyIcc = "apply-icc";
constexpr auto kZoomStep = "zoom-step";
constexpr auto kTbfMib = "tbf-mib";
constexpr auto kPbfMib = "pbf-mib";
constexpr auto kCacheType = "cache-type";
constexpr auto kCacheTypeArena = "arena";
constexpr auto kCacheTypeLevel = "level";

QString resolve_path ( QString value, const QString &base )
{
	if (value.isEmpty())
		return {};
	if (value == QStringLiteral( "~" ))
		value = QDir::homePath();
	else if (value.startsWith( QStringLiteral( "~/" ) ))
		value = QDir::home().filePath( value.mid( 2 ) );
	return QDir::cleanPath( QDir::isAbsolutePath( value ) ? value : QDir( base ).absoluteFilePath( value ) );
}


QString settings_error ( const QString &path, QSettings::Status status )
{
	return status == QSettings::FormatError
		? QStringLiteral( "Invalid configuration/status syntax: %1" ).arg( path )
		: QStringLiteral( "Unable to read or atomically write settings: %1" ).arg( path );
}

} // namespace


// The reader's default cache options.
void default_cache ( uint64_t *tbf_mib, uint64_t *pbf_mib, uint32_t *topology )
{
	const auto defaults = pyra::test::reader_options();
	*tbf_mib = defaults.compressed_cache_bytes / kBytesPerMiB;
	*pbf_mib = defaults.decoded_cache_bytes / kBytesPerMiB;
	*topology = defaults.cache_topology;
}

ViewerSettings::ViewerSettings ( const QString &directory )
	: directory_( QFileInfo( directory ).absoluteFilePath() )
{
}


QString ViewerSettings::default_directory ()
{
	return QDir( QStandardPaths::writableLocation( QStandardPaths::GenericConfigLocation ) )
		.filePath( QStringLiteral( "pyra_gui_test" ) );
}


QString ViewerSettings::default_image_directory ()
{
	return QString::fromUtf8( PYRA_GUI_IMAGE_DIRECTORY );
}


QString ViewerSettings::config_path () const
{
	return QDir( directory_ ).filePath( QLatin1String( kConfigFile ) );
}


QString ViewerSettings::status_path () const
{
	return QDir( directory_ ).filePath( QLatin1String( kStatusFile ) );
}


QStringList ViewerSettings::load ()
{
	auto errors = QStringList{};
	image_directory_ = default_image_directory();
	last_image_.clear();
	recording_ = {};
	view_halo_percent_ = kViewHaloDefaultPercent;
	slide_report_ = false;
	apply_icc_ = false;
	zoom_step_ = pyra::pvue::kZoomStepDefault;
	default_cache( &tbf_mib_, &pbf_mib_, &cache_topology_ );
	if (!QDir().mkpath( directory_ ))
		errors.append( QStringLiteral( "Unable to create settings directory: %1" ).arg( directory_ ) );
	{
		auto config = QSettings( config_path(), QSettings::IniFormat );
		config.setAtomicSyncRequired( true );
		if (!QFileInfo::exists( config_path() )) {
			config.setValue( QLatin1String( kImagePath ), default_image_directory() );
			config.sync();
		}
		const auto value = config.value( QLatin1String( kImagePath ), default_image_directory() ).toString();
		if (config.status() != QSettings::NoError)
			errors.append( settings_error( config_path(), config.status() ) );
		else if (!value.isEmpty() && value != QStringLiteral( "~/images" ))
			image_directory_ = resolve_path( value, directory_ );
	}
// Status is read after config, so relative saved paths use the configured image directory.
	if (QFileInfo::exists( status_path() )) {
		auto status = QSettings( status_path(), QSettings::IniFormat );
		const auto value = status.value( QLatin1String( kLastImage ) ).toString();
		if (status.status() != QSettings::NoError)
			errors.append( settings_error( status_path(), status.status() ) );
		else {
			last_image_ = resolve_path( value, image_directory_ );
			if (status.contains( QLatin1String( kViewHalo ) )) {
				auto valid = false;
				const auto halo = status.value( QLatin1String( kViewHalo ) ).toInt( &valid );
				if (valid && halo >= 0 && halo <= kViewHaloMaxPercent)
					view_halo_percent_ = halo;
				else
					errors.append( QStringLiteral( "%1: %2 must be 0..%3; using %4" ).arg( status_path(),
						QLatin1String( kViewHalo ) ).arg( kViewHaloMaxPercent ).arg( kViewHaloDefaultPercent ) );
			}
			slide_report_ = status.value( QLatin1String( kSlideReport ), false ).toBool();
			apply_icc_ = status.value( QLatin1String( kApplyIcc ), false ).toBool();
			if (status.contains( QLatin1String( kZoomStep ) )) {
				auto valid = false;
				const auto step = status.value( QLatin1String( kZoomStep ) ).toDouble( &valid );
				if (valid && step >= pyra::pvue::kZoomStepMin && step <= pyra::pvue::kZoomStepMax)
					zoom_step_ = step;
				else
					errors.append( QStringLiteral( "%1: %2 must be %3..%4; using %5" ).arg( status_path(),
						QLatin1String( kZoomStep ) ).arg( pyra::pvue::kZoomStepMin ).arg( pyra::pvue::kZoomStepMax )
						.arg( pyra::pvue::kZoomStepDefault ) );
			}
			const auto read_mib = [&] ( const char *key, int minimum, uint64_t *value ) {
				if (!status.contains( QLatin1String( key ) ))
					return;
				auto valid = false;
				const auto mib = status.value( QLatin1String( key ) ).toLongLong( &valid );
				if (valid && mib >= minimum && mib <= kCacheMaxMiB)
					*value = uint64_t( mib );
				else
					errors.append( QStringLiteral( "%1: %2 must be %3..%4 MiB; using %5" ).arg( status_path(),
						QLatin1String( key ) ).arg( minimum ).arg( kCacheMaxMiB ).arg( qulonglong( *value ) ) );
			};
			read_mib( kTbfMib, 1, &tbf_mib_ );
			read_mib( kPbfMib, 0, &pbf_mib_ );
			if (status.contains( QLatin1String( kCacheType ) )) {
				const auto type = status.value( QLatin1String( kCacheType ) ).toString();
				if (type == QLatin1String( kCacheTypeArena ))
					cache_topology_ = PYRA_CACHE_ARENA;
				else if (type == QLatin1String( kCacheTypeLevel ))
					cache_topology_ = PYRA_CACHE_PER_LEVEL;
				else
					errors.append( QStringLiteral( "%1: %2 must be %3 or %4" ).arg( status_path(),
						QLatin1String( kCacheType ), QLatin1String( kCacheTypeArena ), QLatin1String( kCacheTypeLevel ) ) );
			}
			if (status.contains( QLatin1String( kRecording ) )) {
				auto error = QString{};
				if (!decode_recording( status.value( QLatin1String( kRecording ) ).toByteArray(), &recording_, &error ))
					errors.append( QStringLiteral( "%1: %2" ).arg( status_path(), error ) );
			}
		}
	}
	return errors;
}


QString ViewerSettings::startup_image ( const QString &explicit_image ) const
{
	return explicit_image.isEmpty() ? last_image_ : resolve_path( explicit_image, QDir::currentPath() );
}


void ViewerSettings::image_loaded ( const QString &path )
{
	if (!path.isEmpty()) {
		last_image_ = resolve_path( path, QDir::currentPath() );
	}
}


void ViewerSettings::set_view_halo_percent ( int percent )
{
	view_halo_percent_ = pyra::pvue::view_halo_setting( double( percent ) );
}


void ViewerSettings::set_zoom_step ( double step )
{
	zoom_step_ = pyra::pvue::nav_zoom_step( step );
}


pyra_context_options ViewerSettings::reader_options () const
{
	auto options = pyra::test::reader_options();
	options.compressed_cache_bytes = tbf_mib_ * kBytesPerMiB;
	options.decoded_cache_bytes = pbf_mib_ * kBytesPerMiB;
	options.cache_topology = cache_topology_;
	return options;
}


void ViewerSettings::set_reader_options ( const pyra_context_options &options )
{
	tbf_mib_ = options.compressed_cache_bytes / kBytesPerMiB;
	pbf_mib_ = options.decoded_cache_bytes / kBytesPerMiB;
	cache_topology_ = options.cache_topology;
}


// The recording is saved whichever slide is open; it belongs to no file. An
// unsuccessful startup (no image, nothing recorded) leaves the previous session.
void ViewerSettings::session_saved ( ViewerSession session )
{
	if (session.image.isEmpty() && session.recording.requests.empty())
		return;
	image_loaded( session.image );
	recording_ = std::move( session.recording );
}


bool ViewerSettings::save_status ( QString *error ) const
{
	if (!QDir().mkpath( directory_ )) {
		if (error)
			*error = QStringLiteral( "Unable to create status directory: %1" ).arg( directory_ );
		return false;
	}
	auto status = QSettings( status_path(), QSettings::IniFormat );
	status.setAtomicSyncRequired( true );
	status.setValue( QLatin1String( kLastImage ), last_image_ );
	status.setValue( QLatin1String( kViewHalo ), view_halo_percent_ );
	status.setValue( QLatin1String( kSlideReport ), slide_report_ );
	status.setValue( QLatin1String( kApplyIcc ), apply_icc_ );
	status.setValue( QLatin1String( kZoomStep ), zoom_step_ );
	status.setValue( QLatin1String( kTbfMib ), qulonglong( tbf_mib_ ) );
	status.setValue( QLatin1String( kPbfMib ), qulonglong( pbf_mib_ ) );
	status.setValue( QLatin1String( kCacheType ), QLatin1String(
		cache_topology_ == PYRA_CACHE_PER_LEVEL ? kCacheTypeLevel : kCacheTypeArena ) );
	if (recording_.requests.empty())
		status.remove( QLatin1String( kRecording ) );
	else
		status.setValue( QLatin1String( kRecording ), encode_recording( recording_ ) );
	status.sync();
	if (status.status() != QSettings::NoError) {
		if (error)
			*error = settings_error( status_path(), status.status() );
		return false;
	}
	return true;
}

} // namespace pyra::test
