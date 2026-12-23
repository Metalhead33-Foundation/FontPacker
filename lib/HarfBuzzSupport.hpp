/**
 * @file HarfBuzzSupport.hpp
 * @brief Extraction, reconstruction and shaping helpers for HarfBuzz.
 *
 * A `PreprocessedFontFace` can carry the raw OpenType tables HarfBuzz needs for
 * shaping and layout. This module extracts those tables from the original font
 * file (the same file FreeType reads), stores them in the face and rebuilds an
 * `hb_face_t` from the stored bytes, so an application embedding HarfBuzz can
 * shape text from the `.wodf` container alone, without shipping the original
 * font file.
 *
 * The module also wraps HarfBuzz shaping to produce the simple pair-kerning map
 * stored in `PreprocessedFontFace::kerning`. HarfBuzz applies the full OpenType
 * `GPOS` (and legacy `kern` / AAT) positioning model, which is more expressive
 * than FreeType's `FT_Get_Kerning` legacy-table lookup, so fonts that only
 * carry GPOS kerning finally get kerning pairs too.
 *
 * @see PreprocessedFontFace, BINARY_FORMAT.md
 */

#ifndef HARFBUZZSUPPORT_HPP
#define HARFBUZZSUPPORT_HPP

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include "PreprocessedFontFace.hpp"

/**
 * @brief Opaque HarfBuzz face handle.
 * @typedef hb_face_t
 *
 * Forward-declared so this header does not pull the HarfBuzz headers into every
 * translation unit that includes PreprocessedFontFace.hpp.
 */
struct hb_face_t;

namespace HarfBuzzSupport {

/**
 * @brief Tags of the OpenType tables stored in a `PreprocessedFontFace`.
 *
 * The list covers the tables HarfBuzz consults for character mapping, metrics,
 * OpenType/AAT layout, variations and naming. Glyph outline/bitmap tables
 * (`glyf`, `loca`, `CFF `, `CFF2`, `EBDT`/`EBLC`, `CBDT`/`CBLC`, `sbix`) and
 * colour glyph sources (`SVG `) are intentionally not stored: the SDF tiles
 * replace the outlines and the container has no colour glyph payload.
 *
 * Each tag is a 4-byte OpenType tag (ASCII, big-endian order, e.g. `"GPOS"`).
 * @return Reference to the immutable list of allowed tags.
 */
const QList<QByteArray>& storedTableTags();

/**
 * @brief Test whether a 4-byte OpenType tag is stored in a preprocessed font.
 * @param tag 4-byte tag to test.
 * @return True if HarfBuzzSupport stores this table.
 */
bool isStoredTableTag(const QByteArray& tag);

/**
 * @brief Open a HarfBuzz face from a font file.
 * @param fontPath Path to the TrueType/OpenType font file.
 * @return A new `hb_face_t` owned by the caller, or `nullptr` if the file could
 *         not be read.
 */
hb_face_t* openFaceFromFile(const QString& fontPath);

/**
 * @brief Extract the shaping-relevant OpenType tables from a HarfBuzz face.
 * @param face HarfBuzz face to read; may be `nullptr`.
 * @return Map of 4-byte table tag to raw table bytes. Missing tables are omitted.
 */
QMap<QByteArray, QByteArray> extractTablesFromFace(hb_face_t* face);

/**
 * @brief Read a font file and extract its shaping-relevant OpenType tables.
 * @param fontPath Path to the font file.
 * @return Map of 4-byte table tag to raw table bytes; empty if the file could
 *         not be read.
 */
QMap<QByteArray, QByteArray> extractTablesFromFile(const QString& fontPath);

/**
 * @brief Rebuild a HarfBuzz face from stored OpenType tables.
 *
 * The returned face owns copies of the table bytes (via
 * `HB_MEMORY_MODE_DUPLICATE`), so neither the map nor its byte arrays have to
 * outlive the call.
 * @param tables Map of 4-byte table tag to raw table bytes.
 * @return A new `hb_face_t` owned by the caller, or `nullptr` when the map is
 *         empty.
 */
hb_face_t* createFace(const QMap<QByteArray, QByteArray>& tables);

/**
 * @brief Check whether a face provides kerning through HarfBuzz shaping.
 *
 * Returns true when the face has a legacy `kern`/`kerx` table, an AAT `morx`
 * table, or a `GPOS` table containing a `kern` feature. Fonts with only
 * FreeType's legacy kerning can still fall back to `FT_Get_Kerning`.
 * @param face HarfBuzz face to inspect; may be `nullptr`.
 * @return True if HarfBuzz shaping can produce kerning adjustments.
 */
bool hasKerningInfo(hb_face_t* face);

/**
 * @brief Compute the simple pair-kerning map using HarfBuzz shaping.
 *
 * Every ordered pair of covered code points is shaped as a two-character LTR
 * sequence and the horizontal pen difference relative to the nominal advance
 * of the first glyph is recorded. Adjustments are expressed in pixels at
 * `emPixels` (the FreeType em size `L - P`), with 1/64-pixel precision, so they
 * use the same space as `StoredCharacter::horiAdvance`. Pairs with zero
 * adjustment, or whose shaping does not produce exactly the two expected
 * glyphs, are omitted.
 *
 * This evaluates the full OpenType `GPOS`/legacy `kern`/AAT positioning path,
 * including fonts that have no `kern` table at all.
 * @param face HarfBuzz face to shape with.
 * @param charcodeToGlyphIndex Covered code points mapped to their glyph indices.
 * @param emPixels Em size in pixels (`L - P`); must be non-zero.
 * @return Sparse kerning map keyed by first code point, then second code point.
 */
KerningMap computeKerning(hb_face_t* face,
                          const QMap<uint32_t, uint32_t>& charcodeToGlyphIndex,
                          uint32_t emPixels);

/**
 * @brief Extract the HarfBuzz typographic metrics for a face.
 *
 * Queries `hb_ot_metrics_get_position()` with the font scale set to
 * `emPixels * 64` (1/64 pixel precision) and returns the found values in
 * pixels at `em = emPixels`. Keys are 4-byte HarfBuzz metric tags, e.g.
 * `"xhgt"` (x-height), `"cpht"` (cap height), `"undo"`/`"unds"` (underline),
 * `"stro"`/`"strs"` (strikeout), `"sbxs"`...`"spyo"` (sub/superscript),
 * `"hcrs"`/`"hcrn"`/`"hcof"` (caret), `"hlgp"`/`"vlgp"` (line gaps),
 * `"hcla"`/`"hcld"` (clipping).
 * @param face HarfBuzz face; may be `nullptr`.
 * @param emPixels Em size in pixels (`L - P`).
 * @return Map of metric tag to value in pixels; missing metrics are omitted.
 */
QMap<QByteArray, float> extractTypographicMetrics(hb_face_t* face, uint32_t emPixels);

/**
 * @brief Extract variable-font axes and named instances.
 * @param face HarfBuzz face; may be `nullptr`.
 * @param axes Appended variation axes (in font order).
 * @param instances Appended named instances (in font order).
 */
void extractVariationData(hb_face_t* face,
                          QList<VariationAxis>& axes,
                          QList<NamedInstance>& instances);

/**
 * @brief Extract every localized entry of the OpenType `name` table.
 * @param face HarfBuzz face; may be `nullptr`.
 * @return Localized names sorted by name ID, language and text.
 */
QList<LocalizedName> extractLocalizedNames(hb_face_t* face);

/**
 * @brief Extract Unicode variation-sequence (cmap format 14) mappings.
 * @param face HarfBuzz face; may be `nullptr`.
 * @return Map of variation selector -> (base code point -> variation glyph).
 */
QMap<uint32_t, QMap<uint32_t, uint32_t>> extractVariationSelectorGlyphs(hb_face_t* face);

}

#endif // HARFBUZZSUPPORT_HPP
