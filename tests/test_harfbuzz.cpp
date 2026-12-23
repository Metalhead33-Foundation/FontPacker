#include <catch2/catch_test_macros.hpp>

#include "HarfBuzzSupport.hpp"
#include "SdfGenerationContextSoft.hpp"
#include "test_helpers.hpp"

#include <harfbuzz/hb.h>
#include <harfbuzz/hb-ot.h>

#include <QByteArray>
#include <QCborMap>
#include <QFile>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

/// Pick a deterministic system font for the integration test, or return an
/// empty string so the test can skip cleanly.
QString testFontPath()
{
	const QString fromEnv = QString::fromLocal8Bit(qgetenv("FONTPACKER_TEST_FONT"));
	if(!fromEnv.isEmpty() && QFile::exists(fromEnv)) return fromEnv;
	const QStringList candidates = {
		QStringLiteral("/usr/share/fonts/dejavu/DejaVuSans.ttf"),
		QStringLiteral("/usr/share/fonts/droid/DroidSans.ttf"),
		QStringLiteral("/usr/share/fonts/corefonts/arial.ttf"),
		QStringLiteral("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
		QStringLiteral("/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf")
	};
	for(const QString& candidate : candidates) {
		if(QFile::exists(candidate)) return candidate;
	}
	return {};
}

struct ShapedGlyph {
	uint32_t glyph = 0;
	int32_t advance = 0;
	int32_t offset = 0;
	bool operator==(const ShapedGlyph& other) const {
		return glyph == other.glyph && advance == other.advance && offset == other.offset;
	}
};

std::vector<ShapedGlyph> shapeText(hb_face_t* face, const char* text, uint32_t emPixels)
{
	std::vector<ShapedGlyph> result;
	if(!face) return result;
	hb_font_t* font = hb_font_create(face);
	if(!font) return result;
	hb_ot_font_set_funcs(font);
	hb_font_set_scale(font, static_cast<int>(emPixels) * 64, static_cast<int>(emPixels) * 64);

	hb_buffer_t* buffer = hb_buffer_create();
	hb_buffer_add_utf8(buffer, text, -1, 0, -1);
	hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
	hb_buffer_guess_segment_properties(buffer);
	hb_shape(font, buffer, nullptr, 0);

	unsigned int count = 0;
	hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
	hb_glyph_position_t* position = hb_buffer_get_glyph_positions(buffer, &count);
	for(unsigned int i = 0; i < count; ++i) {
		result.push_back(ShapedGlyph{info[i].codepoint, position[i].x_advance, position[i].x_offset});
	}

	hb_buffer_destroy(buffer);
	hb_font_destroy(font);
	return result;
}

QMap<uint32_t, uint32_t> nominalGlyphMap(hb_face_t* face)
{
	QMap<uint32_t, uint32_t> map;
	hb_font_t* font = hb_font_create(face);
	if(!font) return map;
	hb_ot_font_set_funcs(font);
	for(uint32_t codePoint = 0x20; codePoint < 0x7F; ++codePoint) {
		hb_codepoint_t glyph = 0;
		if(hb_font_get_nominal_glyph(font, codePoint, &glyph) && glyph != 0) {
			map.insert(codePoint, glyph);
		}
	}
	hb_font_destroy(font);
	return map;
}

bool sameShaped(const std::vector<ShapedGlyph>& lhs, const std::vector<ShapedGlyph>& rhs)
{
	if(lhs.size() != rhs.size()) return false;
	for(size_t i = 0; i < lhs.size(); ++i) {
		if(!(lhs[i] == rhs[i])) return false;
	}
	return true;
}

/// Build a v4 font face carrying only the stored OpenType tables (no SDF glyphs).
PreprocessedFontFace makeFaceWithTables(const QMap<QByteArray, QByteArray>& tables)
{
	PreprocessedFontFace face;
	face.version = 4;
	face.fontFamilyName = QStringLiteral("HarfBuzzTest");
	face.type = SDF;
	face.distType = Manhattan;
	face.hasVert = false;
	face.setImageFormat(QByteArrayLiteral("PNG"));
	face.bitmap_logical_size = 64;
	face.bitmap_size = 64;
	face.bitmap_padding = 8;
	face.unitsPerEm = 2048;
	face.openTypeTables = tables;
	return face;
}

const std::vector<const char*>& shapingSamples()
{
	static const std::vector<const char*> samples = {
		"AV To fi",
		"office ffi",
		"WAVE Hello 123"
	};
	return samples;
}

}

TEST_CASE("OpenType tables round-trip into an equivalent HarfBuzz face", "[harfbuzz][v4]")
{
	const QString path = testFontPath();
	if(path.isEmpty()) SKIP("No system test font available.");

	hb_face_t* original = HarfBuzzSupport::openFaceFromFile(path);
	REQUIRE(original != nullptr);
	const QMap<QByteArray, QByteArray> tables = HarfBuzzSupport::extractTablesFromFace(original);
	CHECK(tables.contains(QByteArrayLiteral("cmap")));
	CHECK(tables.contains(QByteArrayLiteral("head")));
	CHECK(tables.contains(QByteArrayLiteral("hmtx")));
	CHECK(tables.contains(QByteArrayLiteral("maxp")));
	// Outline tables are replaced by the SDF tiles and must not be stored.
	CHECK_FALSE(tables.contains(QByteArrayLiteral("glyf")));
	CHECK_FALSE(tables.contains(QByteArrayLiteral("loca")));
	CHECK_FALSE(tables.contains(QByteArrayLiteral("CFF ")));
	// extractTablesFromFile agrees with the face-based extraction.
	const QMap<QByteArray, QByteArray> tablesFromFile = HarfBuzzSupport::extractTablesFromFile(path);
	const bool sameTables = (tablesFromFile == tables);
	CHECK(sameTables);

	PreprocessedFontFace face;
	face.openTypeTables = tables;
	REQUIRE(face.hasOpenTypeTables());
	hb_face_t* rebuilt = face.createHarfBuzzFace();
	REQUIRE(rebuilt != nullptr);

	CHECK(hb_face_get_upem(rebuilt) == hb_face_get_upem(original));
	CHECK(hb_face_get_glyph_count(rebuilt) == hb_face_get_glyph_count(original));

	const uint32_t em = 1000;
	const std::vector<ShapedGlyph> originalShaped = shapeText(original, "AV To fi", em);
	const std::vector<ShapedGlyph> rebuiltShaped = shapeText(rebuilt, "AV To fi", em);
	REQUIRE_FALSE(originalShaped.empty());
	REQUIRE(originalShaped.size() == rebuiltShaped.size());
	for(size_t i = 0; i < originalShaped.size(); ++i) {
		CHECK(originalShaped[i] == rebuiltShaped[i]);
	}

	const QMap<uint32_t, uint32_t> glyphMap = nominalGlyphMap(original);
	REQUIRE(glyphMap.contains(0x41));
	const KerningMap originalKerning = HarfBuzzSupport::computeKerning(original, glyphMap, em);
	const KerningMap rebuiltKerning = HarfBuzzSupport::computeKerning(rebuilt, glyphMap, em);
	const bool sameKerning = (originalKerning == rebuiltKerning);
	CHECK(sameKerning);

	if(path.contains(QStringLiteral("DroidSans.ttf"))
	   || path.contains(QStringLiteral("DejaVuSans.ttf"))
	   || path.contains(QStringLiteral("arial.ttf"))) {
		// DroidSans only carries GPOS kerning (no legacy kern table), so this
		// exercises the HarfBuzz positioning path.
		REQUIRE(originalKerning.contains(0x41));
		REQUIRE(originalKerning.value(0x41).contains(0x56));
		CHECK(originalKerning.value(0x41).value(0x56).first < 0.0f);
		CHECK(HarfBuzzSupport::hasKerningInfo(original));
	}

	hb_face_destroy(rebuilt);
	hb_face_destroy(original);
}

TEST_CASE("A loaded v4 container's tables feed HarfBuzz without the original font", "[harfbuzz][v4][container]")
{
	const QString path = testFontPath();
	if(path.isEmpty()) SKIP("No system test font available.");

	// Copy the font to a temporary location and then delete it, so the
	// reconstructed face cannot rely on the original file existing.
	QTemporaryDir tempDir;
	REQUIRE(tempDir.isValid());
	const QString tempFont = tempDir.filePath(QStringLiteral("shipped-font.ttf"));
	REQUIRE(QFile::copy(path, tempFont));

	hb_face_t* original = HarfBuzzSupport::openFaceFromFile(tempFont);
	REQUIRE(original != nullptr);
	const QMap<QByteArray, QByteArray> tables = HarfBuzzSupport::extractTablesFromFace(original);
	const unsigned int upem = hb_face_get_upem(original);
	const unsigned int glyphCount = hb_face_get_glyph_count(original);
	const QMap<uint32_t, uint32_t> glyphMap = nominalGlyphMap(original);
	REQUIRE(glyphMap.contains(0x41));

	const uint32_t em = 1000;
	std::vector<std::vector<ShapedGlyph>> expectedShaped;
	for(const char* sample : shapingSamples()) {
		expectedShaped.push_back(shapeText(original, sample, em));
		REQUIRE_FALSE(expectedShaped.back().empty());
	}
	const KerningMap expectedKerning = HarfBuzzSupport::computeKerning(original, glyphMap, em);
	hb_face_destroy(original);
	REQUIRE(QFile::remove(tempFont));
	REQUIRE_FALSE(QFile::exists(tempFont));

	const PreprocessedFontFace source = makeFaceWithTables(tables);

	// Binary round-trip of the real tables.
	const QByteArray binary = test::fontToBinary(source);
	PreprocessedFontFace fromBinary = test::fontFromBinary(binary);
	CHECK(fromBinary.version == 4u);
	const bool binaryTablesMatch = (fromBinary.openTypeTables == tables);
	CHECK(binaryTablesMatch);

	// CBOR round-trip of the real tables.
	PreprocessedFontFace fromCbor;
	fromCbor.fromCbor(source.toCbor());
	CHECK(fromCbor.version == 4u);
	const bool cborTablesMatch = (fromCbor.openTypeTables == tables);
	CHECK(cborTablesMatch);

	// Both deserialized faces must be able to feed HarfBuzz.
	for(PreprocessedFontFace* loaded : { &fromBinary, &fromCbor }) {
		hb_face_t* rebuilt = loaded->createHarfBuzzFace();
		REQUIRE(rebuilt != nullptr);
		// Drop the container bytes: the HarfBuzz face must own its tables.
		loaded->openTypeTables.clear();

		const QMap<QByteArray, QByteArray> rebuiltTables = HarfBuzzSupport::extractTablesFromFace(rebuilt);
		const bool tablesExposed = (rebuiltTables == tables);
		CHECK(tablesExposed);

		CHECK(hb_face_get_upem(rebuilt) == upem);
		CHECK(hb_face_get_glyph_count(rebuilt) == glyphCount);
		const bool sameGlyphMap = (nominalGlyphMap(rebuilt) == glyphMap);
		CHECK(sameGlyphMap);

		const std::vector<const char*>& samples = shapingSamples();
		for(size_t i = 0; i < samples.size(); ++i) {
			const std::vector<ShapedGlyph> shaped = shapeText(rebuilt, samples[i], em);
			const bool matches = sameShaped(expectedShaped[i], shaped);
			CHECK(matches);
		}

		const KerningMap kerning = HarfBuzzSupport::computeKerning(rebuilt, glyphMap, em);
		const bool sameKerning = (kerning == expectedKerning);
		CHECK(sameKerning);

		hb_face_destroy(rebuilt);
	}
}

TEST_CASE("Missing font file yields no HarfBuzz tables", "[harfbuzz]")
{
	CHECK(HarfBuzzSupport::openFaceFromFile(QStringLiteral("/nonexistent/font.ttf")) == nullptr);
	CHECK(HarfBuzzSupport::extractTablesFromFile(QStringLiteral("/nonexistent/font.ttf")).isEmpty());
	CHECK_FALSE(HarfBuzzSupport::hasKerningInfo(nullptr));
	CHECK(HarfBuzzSupport::computeKerning(nullptr, {}, 100).isEmpty());
}

TEST_CASE("processFont stores HarfBuzz tables and extracts OpenType kerning", "[harfbuzz][v5][font]")
{
	const QString path = testFontPath();
	if(path.isEmpty()) SKIP("No system test font available.");

	SDFGenerationArguments args;
	args.mode = SOFTWARE;
	args.type = SDF;
	args.distType = Manhattan;
	args.internalProcessSize = 64;
	args.intendedSize = 0;
	args.padding = 8;
	args.samples_to_check_x = 0;
	args.samples_to_check_y = 0;
	args.font_path = path;
	args.char_min = 0x41; // 'A'
	args.char_max = 0x57; // exclusive; includes 'V' (0x56)
	args.msdfgenColouring = false;
	args.invert = false;
	args.imageFormat = QByteArrayLiteral("PNG");
	args.forceRaster = false;
	args.gammaCorrect = false;
	args.maximizeInsteadOfAverage = false;
	args.midpointAdjustment = std::nullopt;
	args.createMipmaps = false;

	SdfGenerationContextSoft context;
	PreprocessedFontFace face;
	context.processFont(face, args);

	CHECK(face.version == PreprocessedFontFace::CURRENT_VERSION);
	CHECK(face.version == 5u);
	CHECK(face.hasOpenTypeTables());
	CHECK(face.openTypeTables.contains(QByteArrayLiteral("cmap")));
	CHECK(face.storedCharacters.contains(0x41));
	CHECK(face.storedCharacters.contains(0x56));

	// Version 5 face metadata and mappings.
	CHECK(face.numGlyphs > 0);
	CHECK(face.faceFlags != 0);
	CHECK(face.weightClass > 0);
	CHECK(face.widthClass > 0);
	CHECK_FALSE(face.styleName.isEmpty());
	CHECK_FALSE(face.postScriptName.isEmpty());
	CHECK_FALSE(face.localizedNames.isEmpty());
	CHECK(face.xHeight > 0.0f);
	CHECK(face.capHeight > 0.0f);
	REQUIRE(face.codePointToGlyphIndex.contains(0x41));
	const uint32_t glyphA = face.codePointToGlyphIndex.value(0x41);
	CHECK(face.glyphToCodePoints.value(glyphA).contains(0x41));
	const StoredCharacter& charA = face.storedCharacters.value(0x41);
	CHECK(charA.glyphIndex == glyphA);
	CHECK(charA.inkMaxX > charA.inkMinX);
	CHECK(charA.inkMaxY > charA.inkMinY);
	CHECK(charA.linearHoriAdvance > 0.0f);
	if(face.faceFlags & FT_FACE_FLAG_GLYPH_NAMES) {
		CHECK_FALSE(charA.glyphName.isEmpty());
	}
	const StoredCharacter* resolvedA = face.findGlyph(glyphA);
	REQUIRE(resolvedA != nullptr);
	CHECK(resolvedA->glyphIndex == glyphA);

	if(path.contains(QStringLiteral("DroidSans.ttf"))
	   || path.contains(QStringLiteral("DejaVuSans.ttf"))
	   || path.contains(QStringLiteral("arial.ttf"))) {
		REQUIRE(face.kerning.contains(0x41));
		REQUIRE(face.kerning.value(0x41).contains(0x56));
		CHECK(face.kerning.value(0x41).value(0x56).first < 0.0f);
	}

	// The generated container must survive serialization/reload and still feed
	// HarfBuzz identically to the original font.
	const PreprocessedFontFace reloaded = test::fontFromBinary(test::fontToBinary(face));
	CHECK(reloaded.version == 5u);
	const bool tablesReloaded = (reloaded.openTypeTables == face.openTypeTables);
	CHECK(tablesReloaded);
	const bool mappingsReloaded = (reloaded.codePointToGlyphIndex == face.codePointToGlyphIndex)
		&& (reloaded.glyphToCodePoints == face.glyphToCodePoints);
	CHECK(mappingsReloaded);
	CHECK(reloaded.weightClass == face.weightClass);
	CHECK(reloaded.styleName == face.styleName);
	CHECK(reloaded.underlinePosition == face.underlinePosition);
	CHECK(reloaded.xHeight == face.xHeight);
	CHECK(reloaded.localizedNames == face.localizedNames);
	CHECK(reloaded.storedCharacters.value(0x41).glyphIndex == glyphA);
	CHECK(reloaded.storedCharacters.value(0x41).inkMaxX == charA.inkMaxX);
	CHECK(reloaded.storedCharacters.value(0x41).glyphName == charA.glyphName);

	hb_face_t* rebuilt = reloaded.createHarfBuzzFace();
	REQUIRE(rebuilt != nullptr);
	hb_face_t* reference = HarfBuzzSupport::openFaceFromFile(path);
	REQUIRE(reference != nullptr);
	const uint32_t em = args.internalProcessSize - args.padding;
	const std::vector<ShapedGlyph> referenceShaped = shapeText(reference, "AV", em);
	const std::vector<ShapedGlyph> rebuiltShaped = shapeText(rebuilt, "AV", em);
	REQUIRE_FALSE(referenceShaped.empty());
	const bool sameShaping = sameShaped(referenceShaped, rebuiltShaped);
	CHECK(sameShaping);
	hb_face_destroy(reference);
	hb_face_destroy(rebuilt);
}

TEST_CASE("processFont packs explicit glyph ranges into glyphCharacters", "[harfbuzz][v5][font]")
{
	const QString path = testFontPath();
	if(path.isEmpty()) SKIP("No system test font available.");

	SDFGenerationArguments args;
	args.mode = SOFTWARE;
	args.type = SDF;
	args.distType = Manhattan;
	args.internalProcessSize = 32;
	args.intendedSize = 0;
	args.padding = 4;
	args.samples_to_check_x = 0;
	args.samples_to_check_y = 0;
	args.font_path = path;
	args.char_min = 0;
	args.char_max = 0;
	args.glyph_min = 1;
	args.glyph_max = 4;
	args.allGlyphs = false;
	args.msdfgenColouring = false;
	args.invert = false;
	args.imageFormat = QByteArrayLiteral("PNG");
	args.forceRaster = false;
	args.gammaCorrect = false;
	args.maximizeInsteadOfAverage = false;
	args.midpointAdjustment = std::nullopt;
	args.createMipmaps = false;

	SdfGenerationContextSoft context;
	PreprocessedFontFace face;
	context.processFont(face, args);

	CHECK(face.storedCharacters.isEmpty());
	CHECK(face.codePointToGlyphIndex.isEmpty());
	CHECK(face.glyphToCodePoints.isEmpty());
	REQUIRE_FALSE(face.glyphCharacters.isEmpty());
	for(auto it = std::begin(face.glyphCharacters); it != std::end(face.glyphCharacters); ++it) {
		CHECK(it.key() >= 1u);
		CHECK(it.key() < 4u);
		CHECK(it.value().glyphIndex == it.key());
		const StoredCharacter* found = face.findGlyph(it.key());
		REQUIRE(found != nullptr);
		CHECK(found->glyphIndex == it.key());
	}

	const PreprocessedFontFace binaryOut = test::fontFromBinary(test::fontToBinary(face));
	CHECK(binaryOut.glyphCharacters.size() == face.glyphCharacters.size());
	for(auto it = std::begin(face.glyphCharacters); it != std::end(face.glyphCharacters); ++it) {
		REQUIRE(binaryOut.glyphCharacters.contains(it.key()));
		CHECK(binaryOut.glyphCharacters.value(it.key()).glyphIndex == it.key());
		CHECK(binaryOut.glyphCharacters.value(it.key()).sdf == it.value().sdf);
	}

	PreprocessedFontFace cborOut;
	cborOut.fromCbor(face.toCbor());
	CHECK(cborOut.glyphCharacters.size() == face.glyphCharacters.size());
	for(auto it = std::begin(face.glyphCharacters); it != std::end(face.glyphCharacters); ++it) {
		REQUIRE(cborOut.glyphCharacters.contains(it.key()));
		CHECK(cborOut.glyphCharacters.value(it.key()).glyphIndex == it.key());
		CHECK(cborOut.glyphCharacters.value(it.key()).glyphName == it.value().glyphName);
	}
}

TEST_CASE("HarfBuzz variation axes and named instances are extracted", "[harfbuzz][v5]")
{
	const QStringList candidates = {
		QStringLiteral("/usr/share/fonts/cascadia-code/CascadiaCode.ttf"),
		QStringLiteral("/usr/share/fonts/dejavu/DejaVuSans.ttf")
	};
	QString path;
	for(const QString& candidate : candidates) {
		if(QFile::exists(candidate)) { path = candidate; break; }
	}
	if(path.isEmpty()) SKIP("No test font available.");

	hb_face_t* face = HarfBuzzSupport::openFaceFromFile(path);
	REQUIRE(face != nullptr);
	if(hb_ot_var_get_axis_count(face) == 0) {
		hb_face_destroy(face);
		SKIP("Test font is not a variable font.");
	}
	QList<VariationAxis> axes;
	QList<NamedInstance> instances;
	HarfBuzzSupport::extractVariationData(face, axes, instances);
	hb_face_destroy(face);

	REQUIRE_FALSE(axes.isEmpty());
	for(const VariationAxis& axis : axes) {
		CHECK(axis.tag.size() == 4);
		CHECK(axis.minValue < axis.maxValue);
	}
	REQUIRE_FALSE(instances.isEmpty());
	for(const NamedInstance& instance : instances) {
		CHECK(instance.coordinates.size() == axes.size());
	}
}

TEST_CASE("HarfBuzz variation-selector mappings are extracted", "[harfbuzz][v5]")
{
	const QStringList candidates = {
		QStringLiteral("/usr/share/fonts/noto/NotoSansMath-Regular.ttf"),
		QStringLiteral("/usr/share/fonts/sil-padauk/Padauk-Regular.ttf"),
		QStringLiteral("/usr/share/fonts/sil-padauk/PadaukBook-Regular.ttf")
	};
	QString path;
	for(const QString& candidate : candidates) {
		if(QFile::exists(candidate)) { path = candidate; break; }
	}
	if(path.isEmpty()) SKIP("No variation-selector test font available.");

	hb_face_t* face = HarfBuzzSupport::openFaceFromFile(path);
	REQUIRE(face != nullptr);
	const QMap<uint32_t, QMap<uint32_t, uint32_t>> mappings =
		HarfBuzzSupport::extractVariationSelectorGlyphs(face);
	hb_face_destroy(face);

	REQUIRE_FALSE(mappings.isEmpty());
	for(auto selector = std::begin(mappings); selector != std::end(mappings); ++selector) {
		CHECK(selector.key() >= 0xFE00u);
		CHECK_FALSE(selector.value().isEmpty());
		for(auto mapping = std::begin(selector.value()); mapping != std::end(selector.value()); ++mapping) {
			CHECK(mapping.value() != 0u);
		}
	}
}
