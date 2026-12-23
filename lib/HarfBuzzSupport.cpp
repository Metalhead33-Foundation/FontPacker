/**
 * @file HarfBuzzSupport.cpp
 * @brief Implementation of HarfBuzz table extraction, face rebuilding and
 *        shaping-based kerning extraction.
 *
 * See HarfBuzzSupport.hpp and the "HarfBuzz tables" section of BINARY_FORMAT.md.
 */

#include "HarfBuzzSupport.hpp"

#include <harfbuzz/hb.h>
#include <harfbuzz/hb-ot.h>

#include <QFile>
#include <algorithm>
#include <iterator>

namespace {

hb_tag_t bytesToTag(const QByteArray& tag)
{
	if(tag.size() != 4) return HB_TAG_NONE;
	return HB_TAG(static_cast<unsigned char>(tag[0]),
				  static_cast<unsigned char>(tag[1]),
				  static_cast<unsigned char>(tag[2]),
				  static_cast<unsigned char>(tag[3]));
}

bool faceHasTable(hb_face_t* face, hb_tag_t tag)
{
	if(!face) return false;
	hb_blob_t* blob = hb_face_reference_table(face, tag);
	const bool present = blob && hb_blob_get_length(blob) > 0;
	if(blob) hb_blob_destroy(blob);
	return present;
}

bool faceHasGposKernFeature(hb_face_t* face)
{
	if(!face || !faceHasTable(face, HB_OT_TAG_GPOS)) return false;
	hb_set_t* lookups = hb_set_create();
	const hb_tag_t features[] = { HB_TAG('k','e','r','n'), HB_TAG_NONE };
	hb_ot_layout_collect_lookups(face, HB_OT_TAG_GPOS, nullptr, nullptr, features, lookups);
	const bool has = hb_set_get_population(lookups) > 0;
	hb_set_destroy(lookups);
	return has;
}

}

namespace HarfBuzzSupport {

const QList<QByteArray>& storedTableTags()
{
	static const QList<QByteArray> tags = {
		// Character mapping, metrics and identity.
		QByteArrayLiteral("OS/2"), QByteArrayLiteral("cmap"), QByteArrayLiteral("head"),
		QByteArrayLiteral("hhea"), QByteArrayLiteral("hmtx"), QByteArrayLiteral("maxp"),
		QByteArrayLiteral("name"), QByteArrayLiteral("post"), QByteArrayLiteral("vhea"),
		QByteArrayLiteral("vmtx"), QByteArrayLiteral("VORG"),
		// OpenType layout.
		QByteArrayLiteral("BASE"), QByteArrayLiteral("GDEF"), QByteArrayLiteral("GSUB"),
		QByteArrayLiteral("GPOS"), QByteArrayLiteral("JSTF"), QByteArrayLiteral("MATH"),
		// Legacy and AAT layout.
		QByteArrayLiteral("ankr"), QByteArrayLiteral("feat"), QByteArrayLiteral("kern"),
		QByteArrayLiteral("kerx"), QByteArrayLiteral("lcar"), QByteArrayLiteral("mort"),
		QByteArrayLiteral("morx"), QByteArrayLiteral("trak"),
		// Variable fonts.
		QByteArrayLiteral("HVAR"), QByteArrayLiteral("MVAR"), QByteArrayLiteral("STAT"),
		QByteArrayLiteral("VVAR"), QByteArrayLiteral("avar"), QByteArrayLiteral("cvar"),
		QByteArrayLiteral("fvar"), QByteArrayLiteral("gvar"),
		// Optional metadata / colour palettes (small, shaping-adjacent tables).
		QByteArrayLiteral("COLR"), QByteArrayLiteral("CPAL"), QByteArrayLiteral("meta")
	};
	return tags;
}

bool isStoredTableTag(const QByteArray& tag)
{
	const QList<QByteArray>& tags = storedTableTags();
	return std::find(std::begin(tags), std::end(tags), tag) != std::end(tags);
}

hb_face_t* openFaceFromFile(const QString& fontPath)
{
	if(fontPath.isEmpty()) return nullptr;
	hb_blob_t* blob = hb_blob_create_from_file_or_fail(QFile::encodeName(fontPath).constData());
	if(!blob) return nullptr;
	hb_face_t* face = hb_face_create(blob, 0);
	hb_blob_destroy(blob);
	return face;
}

QMap<QByteArray, QByteArray> extractTablesFromFace(hb_face_t* face)
{
	QMap<QByteArray, QByteArray> tables;
	if(!face) return tables;
	for(const QByteArray& tag : storedTableTags()) {
		hb_blob_t* blob = hb_face_reference_table(face, bytesToTag(tag));
		if(!blob) continue;
		unsigned int length = 0;
		const char* data = hb_blob_get_data(blob, &length);
		if(data && length > 0) {
			tables.insert(tag, QByteArray(data, static_cast<int>(length)));
		}
		hb_blob_destroy(blob);
	}
	return tables;
}

QMap<QByteArray, QByteArray> extractTablesFromFile(const QString& fontPath)
{
	hb_face_t* face = openFaceFromFile(fontPath);
	if(!face) return {};
	QMap<QByteArray, QByteArray> tables = extractTablesFromFace(face);
	hb_face_destroy(face);
	return tables;
}

hb_face_t* createFace(const QMap<QByteArray, QByteArray>& tables)
{
	if(tables.isEmpty()) return nullptr;
	hb_face_t* face = hb_face_builder_create();
	if(!face) return nullptr;
	for(auto it = std::begin(tables); it != std::end(tables); ++it) {
		if(it.key().size() != 4 || it.value().isEmpty()) continue;
		hb_blob_t* blob = hb_blob_create(it.value().constData(),
									   static_cast<unsigned int>(it.value().size()),
									   HB_MEMORY_MODE_DUPLICATE,
									   nullptr,
									   nullptr);
		if(!blob) continue;
		hb_face_builder_add_table(face, bytesToTag(it.key()), blob);
		hb_blob_destroy(blob);
	}
	return face;
}

bool hasKerningInfo(hb_face_t* face)
{
	if(!face) return false;
	if(faceHasTable(face, HB_TAG('k','e','r','n'))
	   || faceHasTable(face, HB_TAG('k','e','r','x'))
	   || faceHasTable(face, HB_TAG('m','o','r','x'))) {
		return true;
	}
	return faceHasGposKernFeature(face);
}

KerningMap computeKerning(hb_face_t* face,
                          const QMap<uint32_t, uint32_t>& charcodeToGlyphIndex,
                          uint32_t emPixels)
{
	KerningMap result;
	if(!face || emPixels == 0 || charcodeToGlyphIndex.isEmpty()) return result;

	// Shape in 1/64 pixels so the result matches the 26.6 precision of the
	// FreeType metrics stored in StoredCharacter.
	const int scale = static_cast<int>(emPixels) * 64;
	hb_font_t* font = hb_font_create(face);
	if(!font) return result;
	hb_ot_font_set_funcs(font);
	hb_font_set_scale(font, scale, scale);

	hb_buffer_t* buffer = hb_buffer_create();
	if(!buffer) {
		hb_font_destroy(font);
		return result;
	}

	// Only kerning is wanted; keep common substitution features out of the way
	// so the shaped glyphs stay the two glyphs we asked for.
	const hb_feature_t features[] = {
		{ HB_TAG('l','i','g','a'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
		{ HB_TAG('c','l','i','g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
		{ HB_TAG('c','a','l','t'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
		{ HB_TAG('d','l','i','g'), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END }
	};

	for(auto first = std::begin(charcodeToGlyphIndex); first != std::end(charcodeToGlyphIndex); ++first) {
		const hb_codepoint_t firstCodePoint = static_cast<hb_codepoint_t>(first.key());
		const hb_codepoint_t firstGlyph = static_cast<hb_codepoint_t>(first.value());
		const hb_position_t nominalAdvance = hb_font_get_glyph_h_advance(font, firstGlyph);

		PerCharacterKerning perChar;
		for(auto second = std::begin(charcodeToGlyphIndex); second != std::end(charcodeToGlyphIndex); ++second) {
			const hb_codepoint_t secondCodePoint = static_cast<hb_codepoint_t>(second.key());
			const hb_codepoint_t secondGlyph = static_cast<hb_codepoint_t>(second.value());

			hb_buffer_clear_contents(buffer);
			const hb_codepoint_t text[2] = { firstCodePoint, secondCodePoint };
			hb_buffer_add_utf32(buffer, text, 2, 0, 2);
			hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
			hb_buffer_guess_segment_properties(buffer);
			hb_shape(font, buffer, features, 4);

			unsigned int count = 0;
			hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
			hb_glyph_position_t* position = hb_buffer_get_glyph_positions(buffer, &count);
			if(count != 2 || !info || !position) continue;
			if(info[0].codepoint != firstGlyph || info[1].codepoint != secondGlyph) continue;

			// Pen position where the second glyph is drawn, relative to the
			// nominal advance of the first glyph.
			const hb_position_t shapedPen = position[0].x_advance
										  + position[0].x_offset
										  + position[1].x_offset;
			const hb_position_t delta = shapedPen - nominalAdvance;
			if(delta != 0) {
				const float pixels = static_cast<float>(delta) / 64.0f;
				perChar.insert(second.key(), Vec2f{pixels, 0.0f});
			}
		}
		if(!perChar.isEmpty()) {
			result.insert(first.key(), perChar);
		}
	}

	hb_buffer_destroy(buffer);
	hb_font_destroy(font);
	return result;
}

}
