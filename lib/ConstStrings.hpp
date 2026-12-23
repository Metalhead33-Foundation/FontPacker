/**
 * @file ConstStrings.hpp
 * @brief String constants for the argument map and the CBOR serialization.
 *
 * All keys used by the command line / GUI argument map and by the CBOR
 * representation are declared here, so that producers and consumers cannot
 * drift apart. The binary `.wodf`/`.wodi` formats do not use these strings.
 *
 * @note The CBOR key for `PreprocessedFontFace::bitmap_size` is the legacy
 *       string `"dimensions"`, not `"bitmap_size"`.
 */

#ifndef CONSTSTRINGS_HPP
#define CONSTSTRINGS_HPP
#include <QString>

/** @name Glyph and container CBOR keys
 *  @{ */
extern const QString VALID_KEY;                      ///< `"valid"` - glyph validity flag.
extern const QString VERSION_KEY;                    ///< `"version"` - container format version.
extern const QString CBOR_CONTAINER_TYPE_KEY;        ///< `"containerType"` - container discriminator.
extern const QString CBOR_PREPROCESSED_FONT_FACE_TYPE; ///< `"PreprocessedFontFace"` - font discriminator value.
extern const QString CBOR_STORED_VECTOR_IMAGE_TYPE;  ///< `"StoredVectorImage"` - vector-image discriminator value.
extern const QString WIDTH_KEY;                      ///< `"width"` - glyph box width in pixels.
extern const QString HEIGHT_KEY;                     ///< `"height"` - glyph box height in pixels.
extern const QString BEARING_X_KEY;                  ///< `"bearing_x"` - left bearing in pixels.
extern const QString BEARING_Y_KEY;                  ///< `"bearing_y"` - top bearing in pixels.
extern const QString ADVANCE_X_KEY;                  ///< `"advance_x"` - horizontal advance; float pixels in version 3+; raw 26.6 integer in versions 1/2 (version 1 SVG: plain pixels).
extern const QString ADVANCE_Y_KEY;                  ///< `"advance_y"` - vertical advance; float pixels in version 3+; raw 26.6 integer in versions 1/2 (version 1 SVG: plain pixels).
extern const QString SDF_KEY;                        ///< `"sdf"` - encoded glyph image bytes.
/** @} */

/** @name CLI argument keys and values
 *  @{ */
extern const QString MODE_KEY;                       ///< `"mode"` - backend selection.
extern const QString TYPE_KEY;                       ///< `"type"` - SDF flavour selection.
extern const QString DIST_KEY;                       ///< `"dist"` - distance norm selection.
extern const QString SOFTWARE_MODE_KEY;              ///< `"Software"` - CPU backend name.
extern const QString OPENGL_MODE_KEY;                ///< `"OpenGL"` - compute-shader backend name.
extern const QString OPENCL_MODE_KEY;                ///< `"OpenCL"` - unsupported backend name.
extern const QString SDF_MODE_KEY;                   ///< `"SDF"` - single-channel flavour name.
extern const QString MSDF_MODE_KEY;                  ///< `"MSDF"` - multi-channel flavour name.
extern const QString MSDFA_MODE_KEY;                 ///< `"MSDFA"` - multi-channel with alpha flavour name.
extern const QString MANHATTAN_MODE_KEY;             ///< `"Manhattan"` - L1 norm name.
extern const QString EUCLIDEAN_MODE_KEY;             ///< `"Euclidean"` - L2 norm name.
extern const QString INTERNAL_PROCESS_SIZE_KEY;      ///< `"internalprocesssize"` - `L`, the generation size.
extern const QString INTENDED_SIZE_KEY;              ///< `"intendedsize"` - `S`, the stored size; 0 disables downsampling.
extern const QString PADDING_KEY;                    ///< `"padding"` - `P`, the border inside `L`.
extern const QString SAMPLES_TO_CHECK_X_KEY;         ///< `"samplestocheckx"` - SDF search radius in X; 0 uses the padding.
extern const QString SAMPLES_TO_CHECK_Y_KEY;         ///< `"samplestochecky"` - SDF search radius in Y; 0 uses the padding.
extern const QString CHAR_MIN_KEY;                   ///< `"mincharcode"` - first processed code point (inclusive).
extern const QString CHAR_MAX_KEY;                   ///< `"maxcharcode"` - one past the last processed code point (exclusive).
extern const QString IN_FONT_KEY;                    ///< `"infont"` - input font path.
extern const QString IN_BIN_KEY;                     ///< `"inbin"` - input `.wodf` path.
extern const QString IN_CBOR_KEY;                    ///< `"incbor"` - input CBOR font path.
extern const QString IN_VECTOR_BIN_KEY;              ///< `"invectorbin"` - input `.wodi` path.
extern const QString IN_VECTOR_CBOR_KEY;             ///< `"invectorcbor"` - input CBOR vector-image path.
extern const QString INSPECT_KEY;                    ///< `"inspect"` - print a parsed container summary instead of generating output.
extern const QString IN_SVG_KEY;                     ///< `"insvg"` - input SVG path.
extern const QString OUT_FONT_KEY;                   ///< `"outfont"` - per-glyph file pattern.
extern const QString OUT_BIN_KEY;                    ///< `"outbin"` - output `.wodf` path.
extern const QString OUT_CBOR_KEY;                   ///< `"outcbor"` - output CBOR font path.
extern const QString OUT_VECTOR_BIN_KEY;             ///< `"outvectorbin"` - output `.wodi` path.
extern const QString OUT_VECTOR_CBOR_KEY;            ///< `"outvectorcbor"` - output CBOR vector-image path.
extern const QString DEFAULT_FONT_PATH;              ///< Default `--infont` value used when none is supplied.
/** @} */

/** @name PreprocessedFontFace CBOR keys
 *  @{ */
extern const QString BITMAP_SIZE_KEY;                ///< `"dimensions"` - legacy CBOR key for `bitmap_size` (`S`).
extern const QString BITMAP_LOGICAL_SIZE_KEY;        ///< `"logical_size"` - CBOR key for `bitmap_logical_size` (`L`).
extern const QString GLYPHS_KEY;                     ///< `"glyphs"` - map of code point to glyph map.
extern const QString FONT_NAME_KEY;                  ///< `"fontFamily"` - family name string.
extern const QString HORIBEARINGX_KEY;               ///< `"horiBearingX"` - float horizontal bearing.
extern const QString HORIBEARINGY_KEY;               ///< `"horiBearingY"` - float vertical bearing.
extern const QString HORIADVANCE_KEY;                ///< `"horiAdvance"` - float horizontal advance.
extern const QString VERTBEARINGX_KEY;               ///< `"vertBearingX"` - float vertical-layout bearing X.
extern const QString VERTBEARINGY_KEY;               ///< `"vertBearingY"` - float vertical-layout bearing Y.
extern const QString VERTADVANCE_KEY;                ///< `"vertAdvance"` - float vertical advance.
extern const QString HASVERTICAL_KEY;                ///< `"hasVertical"` - legacy key, not written by the current serializer.
extern const QString LINEARHORIADVANCE_KEY;          ///< `"linearHoriAdvance"` - unhinted linear horizontal advance (version 5+).
extern const QString LINEARVERTADVANCE_KEY;          ///< `"linearVertAdvance"` - unhinted linear vertical advance (version 5+).
extern const QString METRICSWIDTH_KEY;               ///< `"metricsWidth"` - float metric-box width.
extern const QString METRICSHEIGHT_KEY;              ///< `"metricsHeight"` - float metric-box height.
extern const QString HAS_VERT_KEY;                   ///< `"hasVert"` - whether vertical metrics are valid.
extern const QString ASCENDER_KEY;                   ///< `"ascender"` - face ascender in pixels.
extern const QString DESCENDER_KEY;                  ///< `"descender"` - face descender in pixels.
extern const QString FACE_HEIGHT_KEY;                ///< `"faceHeight"` - baseline-to-baseline distance in pixels.
extern const QString MAX_ADVANCE_KEY;                ///< `"maxAdvance"` - maximum advance in pixels.
extern const QString UNITS_PER_EM_KEY;               ///< `"unitsPerEm"` - original design units per EM.
extern const QString DISTANCE_RANGE_X_KEY;           ///< `"distanceRangeX"` - nominal encoded SDF radius in level-0 texels (X).
extern const QString DISTANCE_RANGE_Y_KEY;           ///< `"distanceRangeY"` - nominal encoded SDF radius in level-0 texels (Y).
extern const QString ENCODING_FLAGS_KEY;             ///< `"encodingFlags"` - bitmask of `StoredVectorImage::EncodingFlag` values baked into the pixels.
extern const QString CBOR_MIDPOINT_ADJUSTMENT_KEY;   ///< `"midpointAdjustment"` - baked midpoint divisor (CBOR spelling; the CLI spelling is lower-case).
extern const QString KERNING_KEY;                    ///< `"kerning"` - nested kerning map.
extern const QString OPENTYPE_TABLES_KEY;            ///< `"openTypeTables"` - **version 4+:** map of 4-byte OpenType table tag to raw table bytes (HarfBuzz shaping data).
extern const QString IMAGE_FORMAT_KEY;               ///< `"format"` - encoded image codec name.
/** @} */

/** @name Generation flags and adjustments
 *  @{ */
extern const QString FORCE_RASTER_KEY;               ///< `"forceraster"` - use the bitmap path instead of outlines.
extern const QString GAMMA_CORRECT_KEY;              ///< `"gammacorrect"` - apply the cubic gamma adjustment.
extern const QString MIDPOINT_ADJUSTMENT_KEY;        ///< `"midpointadjustment"` - bake a midpoint divisor.
extern const QString MAXIMIZE_INSTEAD_OF_AVERAGE_KEY; ///< `"maximizeinsteadofaverage"` - max-downsampling.
extern const QString INVERT_KEY;                     ///< `"invert"` - invert the distance values.
extern const QString MSDFGEN_COLOURING;              ///< `"msdfgencoloring"` - msdfgen-style edge colouring.
extern const QString CREATE_MIPMAPS_KEY;             ///< `"createmipmaps"` - store all mip levels in a `.wodi`.
extern const QString GLYPH_MIN_KEY;                  ///< `"minglyphindex"` - first glyph index processed (inclusive).
extern const QString GLYPH_MAX_KEY;                  ///< `"maxglyphindex"` - one past the last glyph index processed (exclusive).
extern const QString ALL_GLYPHS_KEY;                 ///< `"allglyphs"` - process every glyph in the face.
/** @} */

/** @name Version 5 face metadata CBOR keys
 *  @{ */
extern const QString STYLE_NAME_KEY;                 ///< `"styleName"` - face style name.
extern const QString POSTSCRIPT_NAME_KEY;            ///< `"postScriptName"` - PostScript name.
extern const QString STYLE_FLAGS_KEY;                ///< `"styleFlags"` - FreeType style flag bits.
extern const QString NUM_GLYPHS_KEY;                 ///< `"numGlyphs"` - glyph count.
extern const QString FACE_FLAGS_KEY;                 ///< `"faceFlags"` - FreeType face flag bits.
extern const QString WEIGHT_CLASS_KEY;               ///< `"weightClass"` - OS/2 `usWeightClass`.
extern const QString WIDTH_CLASS_KEY;                ///< `"widthClass"` - OS/2 `usWidthClass`.
extern const QString CHARMAP_PLATFORM_ID_KEY;        ///< `"charmapPlatformId"` - selected charmap platform ID.
extern const QString CHARMAP_ENCODING_ID_KEY;        ///< `"charmapEncodingId"` - selected charmap encoding ID.
extern const QString CHARMAP_ENCODING_KEY;           ///< `"charmapEncoding"` - selected FreeType encoding tag.
extern const QString BBOX_MIN_X_KEY;                 ///< `"bboxMinX"` - font bounding box minimum X.
extern const QString BBOX_MIN_Y_KEY;                 ///< `"bboxMinY"` - font bounding box minimum Y.
extern const QString BBOX_MAX_X_KEY;                 ///< `"bboxMaxX"` - font bounding box maximum X.
extern const QString BBOX_MAX_Y_KEY;                 ///< `"bboxMaxY"` - font bounding box maximum Y.
extern const QString UNDERLINE_POSITION_KEY;         ///< `"underlinePosition"` - underline center line.
extern const QString UNDERLINE_THICKNESS_KEY;        ///< `"underlineThickness"` - underline thickness.
extern const QString MAX_ADVANCE_WIDTH_KEY;          ///< `"maxAdvanceWidth"` - face maximum horizontal advance.
extern const QString MAX_ADVANCE_HEIGHT_KEY;         ///< `"maxAdvanceHeight"` - face maximum vertical advance.
extern const QString X_HEIGHT_KEY;                   ///< `"xHeight"` - typographic x-height.
extern const QString CAP_HEIGHT_KEY;                 ///< `"capHeight"` - typographic cap height.
extern const QString STRIKEOUT_POSITION_KEY;         ///< `"strikeoutPosition"` - strikeout line offset.
extern const QString STRIKEOUT_SIZE_KEY;             ///< `"strikeoutSize"` - strikeout line thickness.
extern const QString SUBSCRIPT_X_SIZE_KEY;           ///< `"subscriptXSize"` - subscript em X size.
extern const QString SUBSCRIPT_Y_SIZE_KEY;           ///< `"subscriptYSize"` - subscript em Y size.
extern const QString SUBSCRIPT_X_OFFSET_KEY;         ///< `"subscriptXOffset"` - subscript X offset.
extern const QString SUBSCRIPT_Y_OFFSET_KEY;         ///< `"subscriptYOffset"` - subscript Y offset.
extern const QString SUPERSCRIPT_X_SIZE_KEY;         ///< `"superscriptXSize"` - superscript em X size.
extern const QString SUPERSCRIPT_Y_SIZE_KEY;         ///< `"superscriptYSize"` - superscript em Y size.
extern const QString SUPERSCRIPT_X_OFFSET_KEY;       ///< `"superscriptXOffset"` - superscript X offset.
extern const QString SUPERSCRIPT_Y_OFFSET_KEY;       ///< `"superscriptYOffset"` - superscript Y offset.
extern const QString CARET_RISE_KEY;                 ///< `"caretRise"` - caret rise (slope).
extern const QString CARET_RUN_KEY;                  ///< `"caretRun"` - caret run.
extern const QString CARET_OFFSET_KEY;               ///< `"caretOffset"` - caret offset.
extern const QString HORIZONTAL_LINE_GAP_KEY;        ///< `"horizontalLineGap"` - horizontal line gap.
extern const QString VERTICAL_LINE_GAP_KEY;          ///< `"verticalLineGap"` - vertical line gap.
extern const QString HORIZONTAL_CLIPPING_ASCENT_KEY; ///< `"horizontalClippingAscent"` - clipping ascent.
extern const QString HORIZONTAL_CLIPPING_DESCENT_KEY;///< `"horizontalClippingDescent"` - clipping descent.
extern const QString VERTICAL_ASCENDER_KEY;          ///< `"verticalAscender"` - vertical ascender.
extern const QString VERTICAL_DESCENDER_KEY;         ///< `"verticalDescender"` - vertical descender.
extern const QString VARIATION_AXES_KEY;             ///< `"variationAxes"` - array of variation axis maps.
extern const QString NAMED_INSTANCES_KEY;            ///< `"namedInstances"` - array of named-instance maps.
extern const QString LOCALIZED_NAMES_KEY;            ///< `"localizedNames"` - array of localized name maps.
extern const QString VARIATION_SELECTORS_KEY;        ///< `"variationSelectors"` - UVS selector -> base -> glyph map.
extern const QString BITMAP_STRIKES_KEY;             ///< `"bitmapStrikes"` - array of bitmap strike maps.
extern const QString TRACK_KERNING_KEY;              ///< `"trackKerning"` - array of track-kerning sample maps.
extern const QString CODE_POINT_TO_GLYPH_INDEX_KEY;  ///< `"codePointToGlyphIndex"` - code point -> glyph index map.
extern const QString GLYPH_TO_CODE_POINTS_KEY;       ///< `"glyphToCodePoints"` - glyph index -> array of code points.
extern const QString GLYPH_CHARACTERS_KEY;           ///< `"glyphCharacters"` - glyph index -> glyph map for non-cmap glyphs.
extern const QString AXIS_TAG_KEY;                   ///< `"tag"` - 4-byte OpenType axis tag.
extern const QString AXIS_NAME_KEY;                  ///< `"name"` - axis display name.
extern const QString AXIS_MIN_KEY;                   ///< `"min"` - axis minimum value.
extern const QString AXIS_DEFAULT_KEY;               ///< `"default"` - axis default value.
extern const QString AXIS_MAX_KEY;                   ///< `"max"` - axis maximum value.
extern const QString AXIS_FLAGS_KEY;                 ///< `"flags"` - axis flag bits.
extern const QString INSTANCE_SUBFAMILY_KEY;         ///< `"subfamilyName"` - named instance subfamily name.
extern const QString INSTANCE_COORDINATES_KEY;       ///< `"coordinates"` - named instance design coordinates.
extern const QString LOCALIZED_NAME_ID_KEY;          ///< `"nameId"` - OpenType name ID.
extern const QString LOCALIZED_LANGUAGE_KEY;         ///< `"language"` - BCP 47 language tag.
extern const QString LOCALIZED_TEXT_KEY;             ///< `"text"` - localized name text.
extern const QString STRIKE_X_PPEM_KEY;              ///< `"xPpem"` - bitmap strike horizontal ppem.
extern const QString STRIKE_Y_PPEM_KEY;              ///< `"yPpem"` - bitmap strike vertical ppem.
extern const QString STRIKE_SIZE_KEY;                ///< `"size"` - bitmap strike nominal point size.
extern const QString TRACK_DEGREE_KEY;               ///< `"degree"` - track-kerning degree.
extern const QString TRACK_VALUE_KEY;                ///< `"value"` - track-kerning adjustment.
extern const QString UVS_SELECTOR_KEY;               ///< `"selector"` - Unicode variation selector.
extern const QString UVS_MAPPINGS_KEY;               ///< `"mappings"` - variation selector base -> glyph map.
extern const QString UVS_BASE_KEY;                   ///< `"base"` - base code point.
extern const QString UVS_GLYPH_KEY;                  ///< `"glyph"` - variation glyph index.
extern const QString GLYPH_INDEX_KEY;                ///< `"glyphIndex"` - FreeType glyph index (version 5+).
extern const QString GLYPH_NAME_KEY;                 ///< `"glyphName"` - glyph name (version 5+).
extern const QString INK_MIN_X_KEY;                  ///< `"inkMinX"` - ink bounding box minimum X.
extern const QString INK_MIN_Y_KEY;                  ///< `"inkMinY"` - ink bounding box minimum Y.
extern const QString INK_MAX_X_KEY;                  ///< `"inkMaxX"` - ink bounding box maximum X.
extern const QString INK_MAX_Y_KEY;                  ///< `"inkMaxY"` - ink bounding box maximum Y.
/** @} */

#endif // CONSTSTRINGS_HPP
