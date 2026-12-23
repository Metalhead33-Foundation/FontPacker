/**
 * @file PreprocessedFontFace.hpp
 * @brief In-memory representation of a preprocessed font: face metrics, glyphs, kerning.
 *
 * This is the object serialized as `.wodf` (binary) or as a CBOR map. It owns a
 * map of StoredCharacter glyphs plus the kerning table and the face-wide
 * metrics needed for layout.
 *
 * @section geometry Geometry summary
 * The three size fields are single integers because every stored glyph image is
 * a **square** tile:
 *
 * - `bitmap_logical_size` (`L`) - resolution at which the distance field was
 *   generated; padding is **inside** this size;
 * - `bitmap_padding` (`P`) - border on all four sides, in logical pixels; the
 *   content box is `(L - 2P) x (L - 2P)`;
 * - `bitmap_size` (`S`) - stored image size after downsampling; `0` means
 *   "no downsampling", i.e. the stored images are `L x L`.
 *
 * Glyph images are stretched anisotropically into the content box. The real
 * aspect ratio is recovered from each StoredCharacter's `width`/`height` and
 * bearings. See BINARY_FORMAT.md for the full explanation and formulas.
 *
 * @note For glyphs generated from outlines or SVG, four float fields of each
 *       StoredCharacter (`metricWidth`, `metricHeight`, `horiBearingX`,
 *       `horiBearingY`) are overwritten with the outline bounds by the current
 *       fit step. See StoredCharacter's warning before using them.
 *
 * @see StoredCharacter, KerningMap, BINARY_FORMAT.md
 */

#ifndef PREPROCESSEDFONTFACE_HPP
#define PREPROCESSEDFONTFACE_HPP
#include <array>
#include <cstdint>
#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QCborMap>
#include "SDFGenerationArguments.hpp"
#include "StoredCharacter.hpp"

/**
 * @brief 2D vector represented as a pair of floats.
 * @typedef Vec2f
 *
 * Used for kerning offsets. Components are in pixels at the FreeType pixel size
 * `internalProcessSize - padding`, matching StoredCharacter::horiAdvance.
 */
typedef std::pair<float,float> Vec2f;

/**
 * @brief Map of second-character code points to kerning offset vectors.
 * @typedef PerCharacterKerning
 *
 * For a given first character, maps the second character of a pair to its
 * (x, y) kerning offset. Only non-zero pairs are stored.
 */
typedef QMap<uint32_t,Vec2f> PerCharacterKerning;

/**
 * @brief Map of first-character code points to their per-character kerning data.
 * @typedef KerningMap
 */
typedef QMap<uint32_t,PerCharacterKerning> KerningMap;

/**
 * @brief Serialize PerCharacterKerning to QDataStream.
 * @param stream The data stream to write to.
 * @param processedFontFace The kerning data to serialize.
 * @return Reference to the stream.
 */
QDataStream &operator<<(QDataStream &stream, const PerCharacterKerning &processedFontFace);

/**
 * @brief Deserialize PerCharacterKerning from QDataStream.
 * @param stream The data stream to read from.
 * @param processedFontFace The kerning data to populate.
 * @return Reference to the stream.
 */
QDataStream &operator>>(QDataStream &stream, PerCharacterKerning &processedFontFace);

/**
 * @brief Serialize KerningMap to QDataStream.
 * @param stream The data stream to write to.
 * @param processedFontFace The kerning map to serialize.
 * @return Reference to the stream.
 */
QDataStream &operator<<(QDataStream &stream, const KerningMap &processedFontFace);

/**
 * @brief Deserialize KerningMap from QDataStream.
 * @param stream The data stream to read from.
 * @param processedFontFace The kerning map to populate.
 * @return Reference to the stream.
 */
QDataStream &operator>>(QDataStream &stream, KerningMap &processedFontFace);

/**
 * @brief A complete preprocessed font face.
 * @struct PreprocessedFontFace
 *
 * For font input, the layout fields (`ascender` ... `maxAdvance`) are stored in
 * pixels at the FreeType pixel size `bitmap_logical_size - bitmap_padding`, and
 * `unitsPerEm` is the original design-unit count, so
 * `value_font_units = value_px * unitsPerEm /
 * (bitmap_logical_size - bitmap_padding)`.
 * For SVG input there is no FreeType face: `ascender`/`faceHeight` are the
 * viewport height, `maxAdvance` is the viewport width, `descender` is 0 and
 * `unitsPerEm` is the viewport height; all values are in SVG user units.
 *
 * `storedCharacters` is keyed by Unicode code point. Every value's `sdf` member
 * is one independently encoded square tile; there is no atlas in this object.
 *
 * @section versioning Format versions
 * Version 2 added the nominal encoded distance ranges (`distanceRangeX/Y`),
 * the `encodingFlags` bitmask and `midpointAdjustment` to the header, and
 * defined `bitmap_size` to always contain the actual stored square size.
 * Version 3 additionally changes every glyph's `advance_x` / `advance_y` from
 * a raw 26.6 fixed-point integer to a **float in pixels**; the field size is
 * unchanged, so all offsets are identical.
 * Version 4 adds a section of raw OpenType tables (`openTypeTables`) after the
 * fixed header, holding the shaping/layout tables HarfBuzz needs (`cmap`,
 * `hmtx`, `GSUB`, `GPOS`, ...) so that an application can shape text from the
 * container alone without the original font file.
 * Version 5 adds face/typographic metadata (including `weightClass`), variable
 * font axes/instances, localized names, bitmap strikes, track kerning, UVS
 * mappings, glyph-index mappings (`codePointToGlyphIndex`, `glyphToCodePoints`,
 * `glyphCharacters`) and per-glyph `glyphIndex`/ink-bounds/name/linear advances.
 * New generation writes version 5. The reader accepts versions 1-5. A loaded
 * older file stays at its original version when rewritten, because its glyph
 * layout/advance encoding (and, for versions below 4/5, its absence of
 * HarfBuzz tables and version 5 metadata) cannot be converted without the
 * original font. Version 1 also uses the old bounds-based vector fit and stores
 * plain pixel advances for SVG-backed faces; version 2 uses the current metric
 * semantics but still stores raw 26.6 advances.
 *
 * @note `distanceRangeX/Y` are the same **nominal** values stored by
 *       StoredVectorImage: `(samples/2 or padding) * S / L`. Both backends
 *       normalise each image independently (see BINARY_FORMAT.md), so the
 *       actual value range of a glyph can be smaller than this nominal radius.
 *       For a version 1 file the fields are reconstructed in memory from `P`,
 *       `S` and `L` but are not written back.
 */
/**
 * @brief One OpenType variation axis (version 5+).
 */
struct VariationAxis {
	QByteArray tag;            ///< 4-byte axis tag, e.g. `"wght"`.
	QString name;              ///< Localized axis display name (default language); may be empty.
	float minValue = 0.0f;     ///< Minimum user-space value.
	float defaultValue = 0.0f; ///< Default user-space value.
	float maxValue = 0.0f;     ///< Maximum user-space value.
	uint32_t flags = 0;        ///< HarfBuzz `hb_ot_var_axis_flags_t` bits (e.g. hidden).
	bool operator==(const VariationAxis&) const = default;
};

/**
 * @brief One named instance of a variable font (version 5+).
 */
struct NamedInstance {
	QString subfamilyName;     ///< Subfamily name resolved from the `name` table; may be empty.
	QString postScriptName;    ///< PostScript name resolved from the `name` table; may be empty.
	QList<float> coordinates;  ///< Design-space coordinates, one per `variationAxes` entry.
	bool operator==(const NamedInstance&) const = default;
};

/**
 * @brief One localized `name` table entry (version 5+).
 */
struct LocalizedName {
	uint32_t nameId = 0;       ///< OpenType name ID.
	QString language;          ///< BCP 47 language tag; may be empty for the default language.
	QString text;              ///< Decoded UTF-8 text.
	bool operator==(const LocalizedName&) const = default;
};

/**
 * @brief One embedded bitmap strike (version 5+).
 */
struct BitmapStrike {
	float xPpem = 0.0f;        ///< Horizontal ppem in pixels (`FT_Bitmap_Size::x_ppem / 64`).
	float yPpem = 0.0f;        ///< Vertical ppem in pixels (`FT_Bitmap_Size::y_ppem / 64`).
	float width = 0.0f;        ///< Average glyph width in pixels.
	float height = 0.0f;       ///< Baseline-to-baseline height in pixels.
	float size = 0.0f;         ///< Nominal point size (`FT_Bitmap_Size::size / 64`).
	bool operator==(const BitmapStrike&) const = default;
};

/**
 * @brief One sampled Type1/AFM track-kerning value (version 5+).
 */
struct TrackKerningSample {
	float degree = 0.0f;       ///< Tracking degree passed to `FT_Get_Track_Kerning`.
	float kerning = 0.0f;      ///< Uniform kerning adjustment in pixels at em = L - P.
	bool operator==(const TrackKerningSample&) const = default;
};

struct hb_face_t;

struct PreprocessedFontFace {
	static constexpr std::array<char,4> BINARY_MAGIC{{'W','O','D','F'}}; ///< Magic bytes at the start of every `.wodf` file.
	static constexpr uint32_t CURRENT_VERSION = 5; ///< Current `.wodf` format version: 4 added HarfBuzz OpenType tables; 5 adds glyph-index mappings, ink bounds, glyph names, face/typographic metadata, variation/name/UVS/strike/track-kerning data. Readers accept 1-5 and reject 0 and values above this.

	uint32_t version = CURRENT_VERSION;        ///< Serialization format version written to the header.
	QString fontFamilyName;                    ///< Font family name, serialized as length-prefixed UTF-8 (NUL included).
	SDFType type;                              ///< Distance-field flavour: SDF, MSDF or MSDFA.
	DistanceType distType;                     ///< Distance norm used during generation (Manhattan or Euclidean).
	uint32_t bitmap_size;                      ///< **Stored** square size `S`. Writers always write the real size (falling back to `L`); only historical version 1 files may contain `0` (= same as `bitmap_logical_size`).
	uint32_t bitmap_logical_size;              ///< **Generation** square size `L`; padding is included in it.
	uint32_t bitmap_padding;                   ///< Border `P` on all four sides, in pixels of the `L` grid. Not added on top of `L`.
	bool hasVert;                              ///< Whether the vertical metrics (vertBearing*, vertAdvance) are meaningful.
	std::array<char,8> imageFormat{{'P','N','G','\0','\0','\0','\0','\0'}}; ///< Null-terminated, zero-padded, upper-case image codec name (max 7 characters).
	float ascender = 0.0f;                     ///< Font: ascender in pixels at em = L - P. SVG: viewport height in user units.
	float descender = 0.0f;                    ///< Font: descender in pixels at em = L - P (usually negative). SVG: 0.
	float faceHeight = 0.0f;                   ///< Font: baseline-to-baseline distance in pixels at em = L - P. SVG: viewport height.
	float maxAdvance = 0.0f;                   ///< Font: maximum advance in pixels at em = L - P. SVG: viewport width.
	uint32_t unitsPerEm = 0;                   ///< Font: original design units per EM (converts pixels to font units). SVG: viewport height, not a design-unit count.
	float distanceRangeX = 0.0f;               ///< **Version 2+:** nominal encoded radius in X, in level-0 texels: `(samples_x/2 or padding) * S / L`.
	float distanceRangeY = 0.0f;               ///< **Version 2+:** nominal encoded radius in Y, in level-0 texels; same formula as X.
	uint32_t encodingFlags = 0;                ///< **Version 2+:** bitmask of StoredVectorImage::EncodingFlag values describing transforms baked into the pixels.
	float midpointAdjustment = 1.0f;          ///< **Version 2+:** baked midpoint divisor; only meaningful when EncodingHasMidpointAdjustment is set.
	KerningMap kerning;                        ///< Sparse kerning table; offsets are pixels at em = L - P. For font input it is filled from HarfBuzz shaping when the face has positioning kerning, otherwise from `FT_Get_Kerning`.
	QMap<uint32_t,StoredCharacter> storedCharacters; ///< Glyph payloads keyed by Unicode code point.
	QMap<QByteArray,QByteArray> openTypeTables; ///< **Version 4+:** raw OpenType tables needed by HarfBuzz shaping (`cmap`, `hmtx`, `GSUB`, `GPOS`, ...), keyed by 4-byte table tag. Empty for SVG-backed faces and legacy files.

	// Version 5 face metadata (font input). All float values below are in pixels
	// at em = bitmap_logical_size - bitmap_padding, matching the existing face
	// metrics, unless noted otherwise.
	QString styleName;                        ///< Face style name (`FT_FaceRec::style_name`).
	QString postScriptName;                   ///< PostScript name (`FT_Get_Postscript_Name`).
	uint32_t styleFlags = 0;                  ///< FreeType `FT_STYLE_FLAG_*` bits.
	uint32_t numGlyphs = 0;                   ///< Number of glyphs in the face.
	uint32_t faceFlags = 0;                   ///< FreeType `FT_FACE_FLAG_*` bits.
	uint32_t weightClass = 0;                 ///< OS/2 `usWeightClass` (100..1000; 0 if unavailable).
	uint32_t widthClass = 0;                  ///< OS/2 `usWidthClass` (1..9; 0 if unavailable).
	uint32_t charmapPlatformId = 0;           ///< Selected charmap platform ID.
	uint32_t charmapEncodingId = 0;           ///< Selected charmap encoding ID.
	uint32_t charmapEncoding = 0;             ///< Selected FreeType `FT_Encoding` tag.
	float bboxMinX = 0.0f;                    ///< Font-wide bounding box minimum X.
	float bboxMinY = 0.0f;                    ///< Font-wide bounding box minimum Y (y up).
	float bboxMaxX = 0.0f;                    ///< Font-wide bounding box maximum X.
	float bboxMaxY = 0.0f;                    ///< Font-wide bounding box maximum Y (y up).
	float underlinePosition = 0.0f;           ///< Underline center line offset.
	float underlineThickness = 0.0f;          ///< Underline thickness.
	float maxAdvanceWidth = 0.0f;             ///< Face maximum horizontal advance.
	float maxAdvanceHeight = 0.0f;            ///< Face maximum vertical advance.
	float xHeight = 0.0f;                     ///< Typographic x-height.
	float capHeight = 0.0f;                   ///< Typographic cap height.
	float strikeoutPosition = 0.0f;           ///< Strikeout line offset.
	float strikeoutSize = 0.0f;               ///< Strikeout line thickness.
	float subscriptXSize = 0.0f;              ///< Subscript em X size.
	float subscriptYSize = 0.0f;              ///< Subscript em Y size.
	float subscriptXOffset = 0.0f;            ///< Subscript X offset.
	float subscriptYOffset = 0.0f;            ///< Subscript Y offset.
	float superscriptXSize = 0.0f;            ///< Superscript em X size.
	float superscriptYSize = 0.0f;            ///< Superscript em Y size.
	float superscriptXOffset = 0.0f;          ///< Superscript X offset.
	float superscriptYOffset = 0.0f;          ///< Superscript Y offset.
	float caretRise = 0.0f;                   ///< Horizontal caret rise (slope).
	float caretRun = 0.0f;                    ///< Horizontal caret run.
	float caretOffset = 0.0f;                 ///< Horizontal caret offset.
	float horizontalLineGap = 0.0f;           ///< Horizontal line gap.
	float verticalLineGap = 0.0f;             ///< Vertical line gap.
	float horizontalClippingAscent = 0.0f;    ///< Horizontal clipping ascent.
	float horizontalClippingDescent = 0.0f;   ///< Horizontal clipping descent.
	float verticalAscender = 0.0f;            ///< Vertical ascender.
	float verticalDescender = 0.0f;           ///< Vertical descender.

	// Version 5 collections and mappings (font input).
	QList<VariationAxis> variationAxes;        ///< Variable-font axes, empty for static fonts.
	QList<NamedInstance> namedInstances;       ///< Variable-font named instances.
	QList<LocalizedName> localizedNames;       ///< Localized `name` table entries.
	QList<BitmapStrike> bitmapStrikes;         ///< Embedded bitmap strikes.
	QList<TrackKerningSample> trackKerning;    ///< Sampled Type1/AFM track kerning.
	QMap<uint32_t,QMap<uint32_t,uint32_t>> variationSelectorGlyphs; ///< Unicode variation selector -> base code point -> variation glyph index.
	QMap<uint32_t,uint32_t> codePointToGlyphIndex; ///< Processed code point -> glyph index.
	QMap<uint32_t,QList<uint32_t>> glyphToCodePoints; ///< Glyph index -> processed code points that map to it.
	QMap<uint32_t,StoredCharacter> glyphCharacters; ///< Glyph-index-keyed payloads for glyphs that have no processed code point (e.g. GSUB ligatures/alternates).

	/**
	 * @brief Find the stored glyph for a FreeType glyph index.
	 *
	 * Checks `glyphCharacters` first (glyphs without a code point), then resolves
	 * through `glyphToCodePoints` to the first matching `storedCharacters` entry.
	 * If the mappings are absent (a v5 face created manually) it falls back to a
	 * linear scan by `StoredCharacter::glyphIndex`.
	 * @param glyphIndex FreeType glyph index.
	 * @return Pointer to the stored glyph, or `nullptr` when not present.
	 */
	const StoredCharacter* findGlyph(uint32_t glyphIndex) const;

	/**
	 * @brief Whether the face carries stored HarfBuzz OpenType tables.
	 * @return True if `openTypeTables` is non-empty.
	 */
	bool hasOpenTypeTables() const { return !openTypeTables.isEmpty(); }

	/**
	 * @brief Build a HarfBuzz face from the stored OpenType tables.
	 *
	 * The returned face copies the table bytes, so it is independent of this
	 * object's lifetime. Callers own the result and must release it with
	 * `hb_face_destroy`. The face can be passed to `hb_font_create` followed by
	 * `hb_ot_font_set_funcs` to shape text exactly like the original font,
	 * without shipping that font.
	 * @return A new `hb_face_t`, or `nullptr` when no tables are stored.
	 */
	hb_face_t* createHarfBuzzFace() const;

	/**
	 * @brief Serialize to CBOR format.
	 * @param cbor The CBOR map to populate with data.
	 */
	void toCbor(QCborMap& cbor) const;

	/**
	 * @brief Serialize to CBOR format.
	 * @return A new CBOR map containing the font face data.
	 */
	QCborMap toCbor(void) const;

	/**
	 * @brief Deserialize from CBOR format.
	 * @param cbor The CBOR map to read data from.
	 */
	void fromCbor(const QCborMap& cbor);

	/**
	 * @brief Serialize to binary QDataStream format.
	 * @param dataStream The data stream to write to (must be Qt_4_0, BigEndian).
	 * @see BINARY_FORMAT.md for the complete field order.
	 */
	void toData(QDataStream& dataStream) const;

	/**
	 * @brief Deserialize from binary QDataStream format.
	 * @param dataStream The data stream to read from (must be Qt_4_0, BigEndian).
	 * @see BINARY_FORMAT.md for the complete field order.
	 */
	void fromData(QDataStream& dataStream);

	/**
	 * @brief Set the null-terminated encoded glyph image format.
	 *
	 * The value is trimmed, upper-cased, truncated to 7 bytes and zero-padded.
	 * An empty value falls back to `PNG`.
	 * @param format Image format name accepted by QImageWriter (e.g. PNG, JPG, WEBP).
	 */
	void setImageFormat(const QByteArray& format);

	/**
	 * @brief Get the encoded glyph image format as a NUL-terminated byte array.
	 * @return Image format name accepted by QImageWriter, without the padding.
	 */
	QByteArray imageFormatBytes() const;

	/**
	 * @brief Re-encode and optionally rescale an already loaded font face.
	 *
	 * This is the supported operation for inputs loaded with `--inbin` /
	 * `--incbor`; it never regenerates distance values. Each non-empty glyph
	 * payload is decoded with QImage, rescaled to `newIntendedSize` when that is
	 * non-zero, and re-encoded with `newImageFormat`. The header is updated:
	 * `bitmap_size` becomes the new stored size (or `L` when it was 0),
	 * `imageFormat` becomes `newImageFormat`, and the nominal distance ranges are
	 * scaled with the size ratio. `bitmap_logical_size`, `bitmap_padding`, the
	 * metrics and the kerning table are left untouched.
	 * @param newImageFormat Codec name to write; empty keeps the current codec.
	 * @param newIntendedSize New square stored size `S`; `0` keeps the current size.
	 * @throws std::runtime_error if a payload cannot be decoded or encoded.
	 */
	void repack(const QByteArray& newImageFormat, uint32_t newIntendedSize = 0);

	/**
	 * @brief Export each glyph's encoded payload to an individual file.
	 * @param pattern File path pattern with a `%1` placeholder for the code point
	 *        (e.g. `glyph_%1.png`). The extension should match imageFormat, because
	 *        the bytes are written as stored and not re-encoded.
	 */
	void outToFolder(const QString& pattern) const;
};

/**
 * @brief Serialize PreprocessedFontFace to QDataStream.
 * @param stream The data stream to write to.
 * @param processedFontFace The font face to serialize.
 * @return Reference to the stream.
 */
QDataStream &operator<<(QDataStream &stream, const PreprocessedFontFace &processedFontFace);

/**
 * @brief Deserialize PreprocessedFontFace from QDataStream.
 * @param stream The data stream to read from.
 * @param processedFontFace The font face to populate.
 * @return Reference to the stream.
 */
QDataStream &operator>>(QDataStream &stream, PreprocessedFontFace &processedFontFace);

#endif // PREPROCESSEDFONTFACE_HPP
