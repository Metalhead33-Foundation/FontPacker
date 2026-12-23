/**
 * @file PreprocessedFontFace.cpp
 * @brief Implementation of PreprocessedFontFace serialization and deserialization.
 * 
 * Implements conversion between PreprocessedFontFace structures and:
 * - CBOR format (for JSON-like serialization)
 * - Binary QDataStream format (see BINARY_FORMAT.md)
 * 
 * Also implements kerning map serialization operators.
 */

#include "PreprocessedFontFace.hpp"
#include "StoredCharacter.hpp"
#include "ConstStrings.hpp"
#include "HarfBuzzSupport.hpp"
#include <harfbuzz/hb-ft.h>
#include <QTextStream>
#include <ft2build.h>
#include <cstdint>
#include FT_FREETYPE_H
#include <QImage>
#include <QFile>
#include <QBuffer>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <vector>
#include <cmath>
#include <stdexcept>
#include <QBitArray>
#include <QCborArray>
#include "QDataStreamHelper.hpp"

namespace {

void validatePreprocessedFontFaceVersion(uint32_t version)
{
	if(version == 0 || version > PreprocessedFontFace::CURRENT_VERSION) {
		throw std::runtime_error("Unsupported PreprocessedFontFace format version.");
	}
}

void validatePreprocessedFontFaceMagic(QDataStream& dataStream)
{
	std::array<char,PreprocessedFontFace::BINARY_MAGIC.size()> magic{};
	if(dataStream.readRawData(magic.data(), magic.size()) != static_cast<int>(magic.size()) || magic != PreprocessedFontFace::BINARY_MAGIC) {
		throw std::runtime_error("Invalid PreprocessedFontFace binary magic.");
	}
}

void validatePreprocessedFontFaceCborType(const QCborMap& cbor)
{
	if(cbor.contains(CBOR_CONTAINER_TYPE_KEY) && cbor[CBOR_CONTAINER_TYPE_KEY].toString() != CBOR_PREPROCESSED_FONT_FACE_TYPE) {
		throw std::runtime_error("Invalid PreprocessedFontFace CBOR container type.");
	}
}

void writeV5Header(QDataStream& s, const PreprocessedFontFace& face)
{
	saveToDatastreamAsUtf8(s, face.styleName);
	saveToDatastreamAsUtf8(s, face.postScriptName);
	s << face.styleFlags << face.numGlyphs << face.faceFlags
	  << face.weightClass << face.widthClass
	  << face.charmapPlatformId << face.charmapEncodingId << face.charmapEncoding
	  << face.bboxMinX << face.bboxMinY << face.bboxMaxX << face.bboxMaxY
	  << face.underlinePosition << face.underlineThickness
	  << face.maxAdvanceWidth << face.maxAdvanceHeight
	  << face.xHeight << face.capHeight
	  << face.strikeoutPosition << face.strikeoutSize
	  << face.subscriptXSize << face.subscriptYSize << face.subscriptXOffset << face.subscriptYOffset
	  << face.superscriptXSize << face.superscriptYSize << face.superscriptXOffset << face.superscriptYOffset
	  << face.caretRise << face.caretRun << face.caretOffset
	  << face.horizontalLineGap << face.verticalLineGap
	  << face.horizontalClippingAscent << face.horizontalClippingDescent
	  << face.verticalAscender << face.verticalDescender;

	s << static_cast<uint32_t>(face.variationAxes.size());
	for(const VariationAxis& axis : face.variationAxes) {
		if(axis.tag.size() != 4) {
			throw std::runtime_error("Variation axis tags must be exactly 4 bytes.");
		}
		s.writeRawData(axis.tag.constData(), 4);
		s << axis.minValue << axis.defaultValue << axis.maxValue << axis.flags;
		saveToDatastreamAsUtf8(s, axis.name);
	}

	s << static_cast<uint32_t>(face.namedInstances.size());
	for(const NamedInstance& instance : face.namedInstances) {
		saveToDatastreamAsUtf8(s, instance.subfamilyName);
		saveToDatastreamAsUtf8(s, instance.postScriptName);
		s << static_cast<uint32_t>(instance.coordinates.size());
		for(float coordinate : instance.coordinates) s << coordinate;
	}

	s << static_cast<uint32_t>(face.localizedNames.size());
	for(const LocalizedName& name : face.localizedNames) {
		s << name.nameId;
		saveToDatastreamAsUtf8(s, name.language);
		saveToDatastreamAsUtf8(s, name.text);
	}

	s << static_cast<uint32_t>(face.bitmapStrikes.size());
	for(const BitmapStrike& strike : face.bitmapStrikes) {
		s << strike.xPpem << strike.yPpem << strike.width << strike.height << strike.size;
	}

	s << static_cast<uint32_t>(face.trackKerning.size());
	for(const TrackKerningSample& sample : face.trackKerning) {
		s << sample.degree << sample.kerning;
	}

	s << static_cast<uint32_t>(face.variationSelectorGlyphs.size());
	for(auto selector = std::begin(face.variationSelectorGlyphs); selector != std::end(face.variationSelectorGlyphs); ++selector) {
		s << selector.key() << static_cast<uint32_t>(selector.value().size());
		for(auto mapping = std::begin(selector.value()); mapping != std::end(selector.value()); ++mapping) {
			s << mapping.key() << mapping.value();
		}
	}
}

void writeV5IndexData(QDataStream& s, const PreprocessedFontFace& face, uint32_t version)
{
	s << static_cast<uint32_t>(face.codePointToGlyphIndex.size());
	for(auto it = std::begin(face.codePointToGlyphIndex); it != std::end(face.codePointToGlyphIndex); ++it) {
		s << it.key() << it.value();
	}

	s << static_cast<uint32_t>(face.glyphToCodePoints.size());
	for(auto it = std::begin(face.glyphToCodePoints); it != std::end(face.glyphToCodePoints); ++it) {
		s << it.key() << static_cast<uint32_t>(it.value().size());
		for(uint32_t codePoint : it.value()) s << codePoint;
	}

	s << static_cast<uint32_t>(face.glyphCharacters.size());
	for(auto it = std::begin(face.glyphCharacters); it != std::end(face.glyphCharacters); ++it) {
		s << it.key();
		it.value().toData(s, version, false);
	}
}

void readV5Header(QDataStream& s, PreprocessedFontFace& face)
{
	face.styleName = loadFromDatastreamAsUtf8(s);
	face.postScriptName = loadFromDatastreamAsUtf8(s);
	s >> face.styleFlags >> face.numGlyphs >> face.faceFlags
	  >> face.weightClass >> face.widthClass
	  >> face.charmapPlatformId >> face.charmapEncodingId >> face.charmapEncoding
	  >> face.bboxMinX >> face.bboxMinY >> face.bboxMaxX >> face.bboxMaxY
	  >> face.underlinePosition >> face.underlineThickness
	  >> face.maxAdvanceWidth >> face.maxAdvanceHeight
	  >> face.xHeight >> face.capHeight
	  >> face.strikeoutPosition >> face.strikeoutSize
	  >> face.subscriptXSize >> face.subscriptYSize >> face.subscriptXOffset >> face.subscriptYOffset
	  >> face.superscriptXSize >> face.superscriptYSize >> face.superscriptXOffset >> face.superscriptYOffset
	  >> face.caretRise >> face.caretRun >> face.caretOffset
	  >> face.horizontalLineGap >> face.verticalLineGap
	  >> face.horizontalClippingAscent >> face.horizontalClippingDescent
	  >> face.verticalAscender >> face.verticalDescender;

	uint32_t axisCount = 0;
	s >> axisCount;
	for(uint32_t i = 0; i < axisCount; ++i) {
		VariationAxis axis;
		char tag[4];
		if(s.readRawData(tag, 4) != 4) throw std::runtime_error("Truncated variation axis tag.");
		axis.tag = QByteArray(tag, 4);
		s >> axis.minValue >> axis.defaultValue >> axis.maxValue >> axis.flags;
		axis.name = loadFromDatastreamAsUtf8(s);
		face.variationAxes.append(axis);
	}

	uint32_t instanceCount = 0;
	s >> instanceCount;
	for(uint32_t i = 0; i < instanceCount; ++i) {
		NamedInstance instance;
		instance.subfamilyName = loadFromDatastreamAsUtf8(s);
		instance.postScriptName = loadFromDatastreamAsUtf8(s);
		uint32_t coordCount = 0;
		s >> coordCount;
		for(uint32_t j = 0; j < coordCount; ++j) {
			float coordinate = 0.0f;
			s >> coordinate;
			instance.coordinates.append(coordinate);
		}
		face.namedInstances.append(instance);
	}

	uint32_t nameCount = 0;
	s >> nameCount;
	for(uint32_t i = 0; i < nameCount; ++i) {
		LocalizedName name;
		s >> name.nameId;
		name.language = loadFromDatastreamAsUtf8(s);
		name.text = loadFromDatastreamAsUtf8(s);
		face.localizedNames.append(name);
	}

	uint32_t strikeCount = 0;
	s >> strikeCount;
	for(uint32_t i = 0; i < strikeCount; ++i) {
		BitmapStrike strike;
		s >> strike.xPpem >> strike.yPpem >> strike.width >> strike.height >> strike.size;
		face.bitmapStrikes.append(strike);
	}

	uint32_t trackCount = 0;
	s >> trackCount;
	for(uint32_t i = 0; i < trackCount; ++i) {
		TrackKerningSample sample;
		s >> sample.degree >> sample.kerning;
		face.trackKerning.append(sample);
	}

	uint32_t selectorCount = 0;
	s >> selectorCount;
	for(uint32_t i = 0; i < selectorCount; ++i) {
		uint32_t selector = 0;
		uint32_t mappingCount = 0;
		s >> selector >> mappingCount;
		QMap<uint32_t,uint32_t> mappings;
		for(uint32_t j = 0; j < mappingCount; ++j) {
			uint32_t base = 0;
			uint32_t glyph = 0;
			s >> base >> glyph;
			mappings.insert(base, glyph);
		}
		face.variationSelectorGlyphs.insert(selector, mappings);
	}
}

void readV5IndexData(QDataStream& s, PreprocessedFontFace& face, uint32_t version)
{
	uint32_t codePointMapCount = 0;
	s >> codePointMapCount;
	for(uint32_t i = 0; i < codePointMapCount; ++i) {
		uint32_t codePoint = 0;
		uint32_t glyphIndex = 0;
		s >> codePoint >> glyphIndex;
		face.codePointToGlyphIndex.insert(codePoint, glyphIndex);
	}

	uint32_t glyphMapCount = 0;
	s >> glyphMapCount;
	for(uint32_t i = 0; i < glyphMapCount; ++i) {
		uint32_t glyphIndex = 0;
		uint32_t count = 0;
		s >> glyphIndex >> count;
		QList<uint32_t> codePoints;
		for(uint32_t j = 0; j < count; ++j) {
			uint32_t codePoint = 0;
			s >> codePoint;
			codePoints.append(codePoint);
		}
		face.glyphToCodePoints.insert(glyphIndex, codePoints);
	}

	uint32_t glyphCharCount = 0;
	s >> glyphCharCount;
	for(uint32_t i = 0; i < glyphCharCount; ++i) {
		uint32_t glyphIndex = 0;
		s >> glyphIndex;
		StoredCharacter character;
		character.fromData(s, version, false);
		face.glyphCharacters.insert(glyphIndex, character);
	}
}

void writeV5Cbor(QCborMap& cbor, const PreprocessedFontFace& face)
{
	cbor.insert(STYLE_NAME_KEY, face.styleName);
	cbor.insert(POSTSCRIPT_NAME_KEY, face.postScriptName);
	cbor.insert(STYLE_FLAGS_KEY, face.styleFlags);
	cbor.insert(NUM_GLYPHS_KEY, face.numGlyphs);
	cbor.insert(FACE_FLAGS_KEY, face.faceFlags);
	cbor.insert(WEIGHT_CLASS_KEY, face.weightClass);
	cbor.insert(WIDTH_CLASS_KEY, face.widthClass);
	cbor.insert(CHARMAP_PLATFORM_ID_KEY, face.charmapPlatformId);
	cbor.insert(CHARMAP_ENCODING_ID_KEY, face.charmapEncodingId);
	cbor.insert(CHARMAP_ENCODING_KEY, face.charmapEncoding);

	const auto putFloat = [&cbor](const QString& key, float value) {
		cbor.insert(key, static_cast<double>(value));
	};
	putFloat(BBOX_MIN_X_KEY, face.bboxMinX);
	putFloat(BBOX_MIN_Y_KEY, face.bboxMinY);
	putFloat(BBOX_MAX_X_KEY, face.bboxMaxX);
	putFloat(BBOX_MAX_Y_KEY, face.bboxMaxY);
	putFloat(UNDERLINE_POSITION_KEY, face.underlinePosition);
	putFloat(UNDERLINE_THICKNESS_KEY, face.underlineThickness);
	putFloat(MAX_ADVANCE_WIDTH_KEY, face.maxAdvanceWidth);
	putFloat(MAX_ADVANCE_HEIGHT_KEY, face.maxAdvanceHeight);
	putFloat(X_HEIGHT_KEY, face.xHeight);
	putFloat(CAP_HEIGHT_KEY, face.capHeight);
	putFloat(STRIKEOUT_POSITION_KEY, face.strikeoutPosition);
	putFloat(STRIKEOUT_SIZE_KEY, face.strikeoutSize);
	putFloat(SUBSCRIPT_X_SIZE_KEY, face.subscriptXSize);
	putFloat(SUBSCRIPT_Y_SIZE_KEY, face.subscriptYSize);
	putFloat(SUBSCRIPT_X_OFFSET_KEY, face.subscriptXOffset);
	putFloat(SUBSCRIPT_Y_OFFSET_KEY, face.subscriptYOffset);
	putFloat(SUPERSCRIPT_X_SIZE_KEY, face.superscriptXSize);
	putFloat(SUPERSCRIPT_Y_SIZE_KEY, face.superscriptYSize);
	putFloat(SUPERSCRIPT_X_OFFSET_KEY, face.superscriptXOffset);
	putFloat(SUPERSCRIPT_Y_OFFSET_KEY, face.superscriptYOffset);
	putFloat(CARET_RISE_KEY, face.caretRise);
	putFloat(CARET_RUN_KEY, face.caretRun);
	putFloat(CARET_OFFSET_KEY, face.caretOffset);
	putFloat(HORIZONTAL_LINE_GAP_KEY, face.horizontalLineGap);
	putFloat(VERTICAL_LINE_GAP_KEY, face.verticalLineGap);
	putFloat(HORIZONTAL_CLIPPING_ASCENT_KEY, face.horizontalClippingAscent);
	putFloat(HORIZONTAL_CLIPPING_DESCENT_KEY, face.horizontalClippingDescent);
	putFloat(VERTICAL_ASCENDER_KEY, face.verticalAscender);
	putFloat(VERTICAL_DESCENDER_KEY, face.verticalDescender);

	QCborArray axes;
	for(const VariationAxis& axis : face.variationAxes) {
		QCborMap map;
		map.insert(AXIS_TAG_KEY, QString::fromLatin1(axis.tag));
		map.insert(AXIS_NAME_KEY, axis.name);
		map.insert(AXIS_MIN_KEY, static_cast<double>(axis.minValue));
		map.insert(AXIS_DEFAULT_KEY, static_cast<double>(axis.defaultValue));
		map.insert(AXIS_MAX_KEY, static_cast<double>(axis.maxValue));
		map.insert(AXIS_FLAGS_KEY, axis.flags);
		axes.append(map);
	}
	cbor.insert(VARIATION_AXES_KEY, axes);

	QCborArray instances;
	for(const NamedInstance& instance : face.namedInstances) {
		QCborMap map;
		map.insert(INSTANCE_SUBFAMILY_KEY, instance.subfamilyName);
		map.insert(POSTSCRIPT_NAME_KEY, instance.postScriptName);
		QCborArray coords;
		for(float coordinate : instance.coordinates) coords.append(static_cast<double>(coordinate));
		map.insert(INSTANCE_COORDINATES_KEY, coords);
		instances.append(map);
	}
	cbor.insert(NAMED_INSTANCES_KEY, instances);

	QCborArray names;
	for(const LocalizedName& name : face.localizedNames) {
		QCborMap map;
		map.insert(LOCALIZED_NAME_ID_KEY, name.nameId);
		map.insert(LOCALIZED_LANGUAGE_KEY, name.language);
		map.insert(LOCALIZED_TEXT_KEY, name.text);
		names.append(map);
	}
	cbor.insert(LOCALIZED_NAMES_KEY, names);

	QCborArray strikes;
	for(const BitmapStrike& strike : face.bitmapStrikes) {
		QCborMap map;
		map.insert(STRIKE_X_PPEM_KEY, static_cast<double>(strike.xPpem));
		map.insert(STRIKE_Y_PPEM_KEY, static_cast<double>(strike.yPpem));
		map.insert(WIDTH_KEY, static_cast<double>(strike.width));
		map.insert(HEIGHT_KEY, static_cast<double>(strike.height));
		map.insert(STRIKE_SIZE_KEY, static_cast<double>(strike.size));
		strikes.append(map);
	}
	cbor.insert(BITMAP_STRIKES_KEY, strikes);

	QCborArray track;
	for(const TrackKerningSample& sample : face.trackKerning) {
		QCborMap map;
		map.insert(TRACK_DEGREE_KEY, static_cast<double>(sample.degree));
		map.insert(TRACK_VALUE_KEY, static_cast<double>(sample.kerning));
		track.append(map);
	}
	cbor.insert(TRACK_KERNING_KEY, track);

	QCborMap uvs;
	for(auto selector = std::begin(face.variationSelectorGlyphs); selector != std::end(face.variationSelectorGlyphs); ++selector) {
		QCborMap mappings;
		for(auto mapping = std::begin(selector.value()); mapping != std::end(selector.value()); ++mapping) {
			mappings.insert(mapping.key(), mapping.value());
		}
		uvs.insert(selector.key(), mappings);
	}
	cbor.insert(VARIATION_SELECTORS_KEY, uvs);

	QCborMap codePointMap;
	for(auto it = std::begin(face.codePointToGlyphIndex); it != std::end(face.codePointToGlyphIndex); ++it) {
		codePointMap.insert(it.key(), it.value());
	}
	cbor.insert(CODE_POINT_TO_GLYPH_INDEX_KEY, codePointMap);

	QCborMap glyphToCodePointMap;
	for(auto it = std::begin(face.glyphToCodePoints); it != std::end(face.glyphToCodePoints); ++it) {
		QCborArray array;
		for(uint32_t codePoint : it.value()) array.append(codePoint);
		glyphToCodePointMap.insert(it.key(), array);
	}
	cbor.insert(GLYPH_TO_CODE_POINTS_KEY, glyphToCodePointMap);

	QCborMap glyphCharacters;
	const bool legacySvgAdvances = (face.version == 1 && face.fontFamilyName == QStringLiteral("SVG"));
	for(auto it = std::begin(face.glyphCharacters); it != std::end(face.glyphCharacters); ++it) {
		QCborMap glyphMap;
		it.value().toCbor(glyphMap, face.version, legacySvgAdvances);
		glyphCharacters.insert(it.key(), glyphMap);
	}
	cbor.insert(GLYPH_CHARACTERS_KEY, glyphCharacters);
}

void readV5Cbor(const QCborMap& cbor, PreprocessedFontFace& face)
{
	face.styleName = cbor[STYLE_NAME_KEY].toString();
	face.postScriptName = cbor[POSTSCRIPT_NAME_KEY].toString();
	face.styleFlags = static_cast<uint32_t>(cbor[STYLE_FLAGS_KEY].toInteger(0));
	face.numGlyphs = static_cast<uint32_t>(cbor[NUM_GLYPHS_KEY].toInteger(0));
	face.faceFlags = static_cast<uint32_t>(cbor[FACE_FLAGS_KEY].toInteger(0));
	face.weightClass = static_cast<uint32_t>(cbor[WEIGHT_CLASS_KEY].toInteger(0));
	face.widthClass = static_cast<uint32_t>(cbor[WIDTH_CLASS_KEY].toInteger(0));
	face.charmapPlatformId = static_cast<uint32_t>(cbor[CHARMAP_PLATFORM_ID_KEY].toInteger(0));
	face.charmapEncodingId = static_cast<uint32_t>(cbor[CHARMAP_ENCODING_ID_KEY].toInteger(0));
	face.charmapEncoding = static_cast<uint32_t>(cbor[CHARMAP_ENCODING_KEY].toInteger(0));

	const auto getFloat = [&cbor](const QString& key) {
		return static_cast<float>(cbor[key].toDouble(0.0));
	};
	face.bboxMinX = getFloat(BBOX_MIN_X_KEY);
	face.bboxMinY = getFloat(BBOX_MIN_Y_KEY);
	face.bboxMaxX = getFloat(BBOX_MAX_X_KEY);
	face.bboxMaxY = getFloat(BBOX_MAX_Y_KEY);
	face.underlinePosition = getFloat(UNDERLINE_POSITION_KEY);
	face.underlineThickness = getFloat(UNDERLINE_THICKNESS_KEY);
	face.maxAdvanceWidth = getFloat(MAX_ADVANCE_WIDTH_KEY);
	face.maxAdvanceHeight = getFloat(MAX_ADVANCE_HEIGHT_KEY);
	face.xHeight = getFloat(X_HEIGHT_KEY);
	face.capHeight = getFloat(CAP_HEIGHT_KEY);
	face.strikeoutPosition = getFloat(STRIKEOUT_POSITION_KEY);
	face.strikeoutSize = getFloat(STRIKEOUT_SIZE_KEY);
	face.subscriptXSize = getFloat(SUBSCRIPT_X_SIZE_KEY);
	face.subscriptYSize = getFloat(SUBSCRIPT_Y_SIZE_KEY);
	face.subscriptXOffset = getFloat(SUBSCRIPT_X_OFFSET_KEY);
	face.subscriptYOffset = getFloat(SUBSCRIPT_Y_OFFSET_KEY);
	face.superscriptXSize = getFloat(SUPERSCRIPT_X_SIZE_KEY);
	face.superscriptYSize = getFloat(SUPERSCRIPT_Y_SIZE_KEY);
	face.superscriptXOffset = getFloat(SUPERSCRIPT_X_OFFSET_KEY);
	face.superscriptYOffset = getFloat(SUPERSCRIPT_Y_OFFSET_KEY);
	face.caretRise = getFloat(CARET_RISE_KEY);
	face.caretRun = getFloat(CARET_RUN_KEY);
	face.caretOffset = getFloat(CARET_OFFSET_KEY);
	face.horizontalLineGap = getFloat(HORIZONTAL_LINE_GAP_KEY);
	face.verticalLineGap = getFloat(VERTICAL_LINE_GAP_KEY);
	face.horizontalClippingAscent = getFloat(HORIZONTAL_CLIPPING_ASCENT_KEY);
	face.horizontalClippingDescent = getFloat(HORIZONTAL_CLIPPING_DESCENT_KEY);
	face.verticalAscender = getFloat(VERTICAL_ASCENDER_KEY);
	face.verticalDescender = getFloat(VERTICAL_DESCENDER_KEY);

	const QCborArray axes = cbor[VARIATION_AXES_KEY].toArray();
	for(auto it = std::begin(axes); it != std::end(axes); ++it) {
		const QCborMap map = it->toMap();
		VariationAxis axis;
		axis.tag = map[AXIS_TAG_KEY].toString().toLatin1();
		axis.name = map[AXIS_NAME_KEY].toString();
		axis.minValue = static_cast<float>(map[AXIS_MIN_KEY].toDouble(0.0));
		axis.defaultValue = static_cast<float>(map[AXIS_DEFAULT_KEY].toDouble(0.0));
		axis.maxValue = static_cast<float>(map[AXIS_MAX_KEY].toDouble(0.0));
		axis.flags = static_cast<uint32_t>(map[AXIS_FLAGS_KEY].toInteger(0));
		face.variationAxes.append(axis);
	}

	const QCborArray instances = cbor[NAMED_INSTANCES_KEY].toArray();
	for(auto it = std::begin(instances); it != std::end(instances); ++it) {
		const QCborMap map = it->toMap();
		NamedInstance instance;
		instance.subfamilyName = map[INSTANCE_SUBFAMILY_KEY].toString();
		instance.postScriptName = map[POSTSCRIPT_NAME_KEY].toString();
		const QCborArray coords = map[INSTANCE_COORDINATES_KEY].toArray();
		for(auto coord = std::begin(coords); coord != std::end(coords); ++coord) {
			instance.coordinates.append(static_cast<float>(coord->toDouble(0.0)));
		}
		face.namedInstances.append(instance);
	}

	const QCborArray names = cbor[LOCALIZED_NAMES_KEY].toArray();
	for(auto it = std::begin(names); it != std::end(names); ++it) {
		const QCborMap map = it->toMap();
		LocalizedName name;
		name.nameId = static_cast<uint32_t>(map[LOCALIZED_NAME_ID_KEY].toInteger(0));
		name.language = map[LOCALIZED_LANGUAGE_KEY].toString();
		name.text = map[LOCALIZED_TEXT_KEY].toString();
		face.localizedNames.append(name);
	}

	const QCborArray strikes = cbor[BITMAP_STRIKES_KEY].toArray();
	for(auto it = std::begin(strikes); it != std::end(strikes); ++it) {
		const QCborMap map = it->toMap();
		BitmapStrike strike;
		strike.xPpem = static_cast<float>(map[STRIKE_X_PPEM_KEY].toDouble(0.0));
		strike.yPpem = static_cast<float>(map[STRIKE_Y_PPEM_KEY].toDouble(0.0));
		strike.width = static_cast<float>(map[WIDTH_KEY].toDouble(0.0));
		strike.height = static_cast<float>(map[HEIGHT_KEY].toDouble(0.0));
		strike.size = static_cast<float>(map[STRIKE_SIZE_KEY].toDouble(0.0));
		face.bitmapStrikes.append(strike);
	}

	const QCborArray track = cbor[TRACK_KERNING_KEY].toArray();
	for(auto it = std::begin(track); it != std::end(track); ++it) {
		const QCborMap map = it->toMap();
		TrackKerningSample sample;
		sample.degree = static_cast<float>(map[TRACK_DEGREE_KEY].toDouble(0.0));
		sample.kerning = static_cast<float>(map[TRACK_VALUE_KEY].toDouble(0.0));
		face.trackKerning.append(sample);
	}

	const QCborMap uvs = cbor[VARIATION_SELECTORS_KEY].toMap();
	for(auto selector = std::begin(uvs); selector != std::end(uvs); ++selector) {
		const QCborMap mappingMap = selector.value().toMap();
		QMap<uint32_t,uint32_t> mappings;
		for(auto mapping = std::begin(mappingMap); mapping != std::end(mappingMap); ++mapping) {
			mappings.insert(static_cast<uint32_t>(mapping.key().toInteger()),
							static_cast<uint32_t>(mapping.value().toInteger()));
		}
		face.variationSelectorGlyphs.insert(static_cast<uint32_t>(selector.key().toInteger()), mappings);
	}

	const QCborMap codePointMap = cbor[CODE_POINT_TO_GLYPH_INDEX_KEY].toMap();
	for(auto it = std::begin(codePointMap); it != std::end(codePointMap); ++it) {
		face.codePointToGlyphIndex.insert(static_cast<uint32_t>(it.key().toInteger()),
										  static_cast<uint32_t>(it.value().toInteger()));
	}

	const QCborMap glyphToCodePointMap = cbor[GLYPH_TO_CODE_POINTS_KEY].toMap();
	for(auto it = std::begin(glyphToCodePointMap); it != std::end(glyphToCodePointMap); ++it) {
		QList<uint32_t> codePoints;
		const QCborArray array = it.value().toArray();
		for(auto cp = std::begin(array); cp != std::end(array); ++cp) {
			codePoints.append(static_cast<uint32_t>(cp->toInteger()));
		}
		face.glyphToCodePoints.insert(static_cast<uint32_t>(it.key().toInteger()), codePoints);
	}

	const QCborMap glyphCharacters = cbor[GLYPH_CHARACTERS_KEY].toMap();
	for(auto it = std::begin(glyphCharacters); it != std::end(glyphCharacters); ++it) {
		StoredCharacter character;
		character.fromCbor(it.value().toMap(), face.version, false);
		face.glyphCharacters.insert(static_cast<uint32_t>(it.key().toInteger()), character);
	}
}

}

void PreprocessedFontFace::toCbor(QCborMap& cbor) const
{
	cbor.insert(CBOR_CONTAINER_TYPE_KEY, CBOR_PREPROCESSED_FONT_FACE_TYPE);
	cbor.insert(VERSION_KEY, version);
	cbor.insert(FONT_NAME_KEY,fontFamilyName);
	cbor.insert(TYPE_KEY, static_cast<unsigned>(type));
	cbor.insert(DIST_KEY, static_cast<unsigned>(distType));
	cbor.insert(BITMAP_SIZE_KEY, bitmap_size ? bitmap_size : bitmap_logical_size);
	cbor.insert(BITMAP_LOGICAL_SIZE_KEY, bitmap_logical_size);
	cbor.insert(PADDING_KEY, bitmap_padding);
	cbor.insert(HAS_VERT_KEY, hasVert);
	cbor.insert(IMAGE_FORMAT_KEY, QString::fromLatin1(imageFormatBytes()));
	cbor.insert(ASCENDER_KEY, ascender);
	cbor.insert(DESCENDER_KEY, descender);
	cbor.insert(FACE_HEIGHT_KEY, faceHeight);
	cbor.insert(MAX_ADVANCE_KEY, maxAdvance);
	cbor.insert(UNITS_PER_EM_KEY, unitsPerEm);
	if(version >= 2) {
		cbor.insert(DISTANCE_RANGE_X_KEY, distanceRangeX);
		cbor.insert(DISTANCE_RANGE_Y_KEY, distanceRangeY);
		cbor.insert(ENCODING_FLAGS_KEY, encodingFlags);
		cbor.insert(CBOR_MIDPOINT_ADJUSTMENT_KEY, midpointAdjustment);
	}
	if(version >= 5) {
		writeV5Cbor(cbor, *this);
	}
	const bool legacySvgAdvances = (version == 1 && fontFamilyName == QStringLiteral("SVG"));
	QCborMap tmpMap;
	for(auto it = std::begin(storedCharacters); it != std::end(storedCharacters); ++it) {
		QCborMap glyphMap;
		it.value().toCbor(glyphMap, version, legacySvgAdvances);
		tmpMap.insert(it.key(),glyphMap);
	}
	cbor.insert(GLYPHS_KEY, tmpMap);
	if(version >= 4 && !openTypeTables.isEmpty()) {
		QCborMap tableMap;
		for(auto it = std::begin(openTypeTables); it != std::end(openTypeTables); ++it) {
			tableMap.insert(QString::fromLatin1(it.key()), it.value());
		}
		cbor.insert(OPENTYPE_TABLES_KEY, tableMap);
	}
	QCborMap kerningMap;
	for(auto it = std::begin(kerning) ; it != std::end(kerning) ; ++it ) {
		QCborMap kerningMap2;
		for(auto zt = std::begin(it.value()) ; zt != std::end(it.value()) ; ++zt ) {
			QCborArray arr;
			arr.push_back(zt.value().first);
			arr.push_back(zt.value().second);
			kerningMap2.insert(zt.key(),arr);
		}
		kerningMap.insert(it.key(),kerningMap2);
	}
	cbor.insert(KERNING_KEY, kerningMap);
}

QCborMap PreprocessedFontFace::toCbor() const
{
	QCborMap tmp;
	toCbor(tmp);
	return tmp;
}

void PreprocessedFontFace::fromCbor(const QCborMap& cbor)
{
	validatePreprocessedFontFaceCborType(cbor);
	if(cbor.contains(VERSION_KEY)) {
		this->version = static_cast<uint32_t>(cbor[VERSION_KEY].toInteger(1));
	} else {
		// Old CBOR files had no version; the distance-range key identifies v2.
		this->version = cbor.contains(DISTANCE_RANGE_X_KEY) ? 2u : 1u;
	}
	validatePreprocessedFontFaceVersion(version);
	this->fontFamilyName = cbor[FONT_NAME_KEY].toString();
	this->type = static_cast<SDFType>(cbor[TYPE_KEY].toInteger());
	this->distType = static_cast<DistanceType>(cbor[DIST_KEY].toInteger());
	this->bitmap_size = cbor[BITMAP_SIZE_KEY].toInteger();
	this->bitmap_logical_size = cbor[BITMAP_LOGICAL_SIZE_KEY].toInteger();
	this->bitmap_padding = cbor[PADDING_KEY].toInteger();
	this->hasVert = cbor[HAS_VERT_KEY].toBool();
	setImageFormat(cbor[IMAGE_FORMAT_KEY].toString(QStringLiteral("PNG")).toLatin1());
	this->ascender = cbor[ASCENDER_KEY].toDouble();
	this->descender = cbor[DESCENDER_KEY].toDouble();
	this->faceHeight = cbor[FACE_HEIGHT_KEY].toDouble();
	this->maxAdvance = cbor[MAX_ADVANCE_KEY].toDouble();
	this->unitsPerEm = cbor[UNITS_PER_EM_KEY].toInteger();
	this->distanceRangeX = static_cast<float>(cbor[DISTANCE_RANGE_X_KEY].toDouble(0.0));
	this->distanceRangeY = static_cast<float>(cbor[DISTANCE_RANGE_Y_KEY].toDouble(0.0));
	this->encodingFlags = static_cast<uint32_t>(cbor[ENCODING_FLAGS_KEY].toInteger(0));
	this->midpointAdjustment = static_cast<float>(cbor[CBOR_MIDPOINT_ADJUSTMENT_KEY].toDouble(1.0));
	if(version >= 5) {
		readV5Cbor(cbor, *this);
	}
	QCborMap tmpMap = cbor[GLYPHS_KEY].toMap();
	const bool legacySvgAdvances = (version == 1 && fontFamilyName == QStringLiteral("SVG"));
	for(auto it = std::begin(tmpMap); it != std::end(tmpMap); ++it) {
		unsigned charCode = it.key().toInteger();
		StoredCharacter storedChar;
		storedChar.fromCbor(it.value().toMap(), version, legacySvgAdvances);
		storedCharacters.insert(charCode, storedChar);
	}
	QCborMap kerningMap = cbor[KERNING_KEY].toMap();
	for(auto it = std::begin(kerningMap) ; it != std::end(kerningMap) ; ++it ) {
		QCborMap kerningMap2 = it.value().toMap();
		PerCharacterKerning perCharKern;
		for(auto zt = std::begin(kerningMap2) ; zt != std::end(kerningMap2) ; ++zt ) {
			QCborArray arr = zt->toArray();
			Vec2f tmpVec = { arr[0].toDouble(), arr[1].toDouble() };
			perCharKern.insert(zt.key().toInteger(),tmpVec);
		}
		kerning.insert(it.key().toInteger(),perCharKern);
	}
	if(cbor.contains(OPENTYPE_TABLES_KEY)) {
		const QCborMap tableMap = cbor[OPENTYPE_TABLES_KEY].toMap();
		for(auto it = std::begin(tableMap); it != std::end(tableMap); ++it) {
			const QByteArray tag = it.key().toString().toLatin1();
			if(tag.size() != 4) continue;
			const QByteArray contents = it.value().toByteArray();
			if(!contents.isEmpty()) {
				openTypeTables.insert(tag, contents);
			}
		}
	}
	if(!cbor.contains(DISTANCE_RANGE_X_KEY) && bitmap_logical_size) {
		// Old CBOR files may omit both the fields and an explicit version.
		const float storedSize = static_cast<float>(bitmap_size ? bitmap_size : bitmap_logical_size);
		distanceRangeX = static_cast<float>(bitmap_padding) * storedSize / static_cast<float>(bitmap_logical_size);
		distanceRangeY = distanceRangeX;
	}
	if(version < 2 && bitmap_logical_size) {
		// Version 1 did not store ranges; reconstruct the nominal padding-based value.
		const float storedSize = static_cast<float>(bitmap_size ? bitmap_size : bitmap_logical_size);
		distanceRangeX = static_cast<float>(bitmap_padding) * storedSize / static_cast<float>(bitmap_logical_size);
		distanceRangeY = distanceRangeX;
	}
}

void PreprocessedFontFace::toData(QDataStream& dataStream) const
{
	dataStream.writeRawData(BINARY_MAGIC.data(), BINARY_MAGIC.size());
	dataStream << version;
	saveToDatastreamAsUtf8(dataStream, this->fontFamilyName);
	dataStream << static_cast<uint8_t>(type) << static_cast<uint8_t>(distType) << (bitmap_size ? bitmap_size : bitmap_logical_size) << bitmap_logical_size << bitmap_padding << hasVert;
	dataStream.writeRawData(imageFormat.data(), imageFormat.size());
	dataStream << ascender << descender << faceHeight << maxAdvance << unitsPerEm;
	if(version >= 2) {
		dataStream << distanceRangeX << distanceRangeY << encodingFlags << midpointAdjustment;
	}
	if(version >= 5) {
		writeV5Header(dataStream, *this);
	}
	if(version >= 4) {
		dataStream << static_cast<uint32_t>(openTypeTables.size());
		for(auto it = std::begin(openTypeTables); it != std::end(openTypeTables); ++it) {
			if(it.key().size() != 4) {
				throw std::runtime_error("OpenType table tags must be exactly 4 bytes.");
			}
			dataStream.writeRawData(it.key().constData(), it.key().size());
			dataStream << static_cast<uint32_t>(it.value().size());
			if(!it.value().isEmpty()) {
				dataStream.writeRawData(it.value().constData(), it.value().size());
			}
		}
	}
	dataStream << static_cast<uint32_t>(storedCharacters.size());
	// Write table of contents
	const bool legacySvgAdvances = (version == 1 && fontFamilyName == QStringLiteral("SVG"));
	QMap<uint32_t,uint32_t> offsets;
	auto currOffset = dataStream.device()->pos();
	for(qsizetype i = 0; i < storedCharacters.size(); ++i) {
		dataStream << uint32_t(0) << uint32_t(0);
	}
	dataStream << kerning;
	if(version >= 5) {
		writeV5IndexData(dataStream, *this, version);
	}
	for(auto it = std::begin(storedCharacters); it != std::end(storedCharacters); ++it) {
		auto glyphOffset = dataStream.device()->pos();
		offsets.insert(it.key(), glyphOffset);
		it->toData(dataStream, version, legacySvgAdvances);
	}
	dataStream.device()->seek(currOffset);
	for(auto it = std::begin(offsets); it != std::end(offsets); ++it) {
		dataStream << it.key() << it.value();
	}
}

void PreprocessedFontFace::fromData(QDataStream& dataStream)
{
	{
		validatePreprocessedFontFaceMagic(dataStream);
		dataStream >> version;
		validatePreprocessedFontFaceVersion(version);
		this->fontFamilyName = loadFromDatastreamAsUtf8(dataStream);
	}
	uint8_t tmpType, tmpDist;
	uint32_t charCount;
	dataStream >> tmpType >> tmpDist >> bitmap_size >> bitmap_logical_size >> bitmap_padding >> hasVert;
	dataStream.readRawData(imageFormat.data(), imageFormat.size());
	imageFormat.back() = '\0';
	dataStream >> ascender >> descender >> faceHeight >> maxAdvance >> unitsPerEm;
	if(version >= 2) {
		dataStream >> distanceRangeX >> distanceRangeY >> encodingFlags >> midpointAdjustment;
	}
	if(version >= 5) {
		readV5Header(dataStream, *this);
	}
	if(version >= 4) {
		uint32_t tableCount;
		dataStream >> tableCount;
		for(uint32_t i = 0; i < tableCount; ++i) {
			char tag[4];
			uint32_t tableSize;
			if(dataStream.readRawData(tag, 4) != 4) {
				throw std::runtime_error("Truncated OpenType table header.");
			}
			dataStream >> tableSize;
			if(tableSize > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
				throw std::runtime_error("OpenType table is too large to load.");
			}
			const qint64 available = dataStream.device() ? dataStream.device()->bytesAvailable() : -1;
			if(available >= 0 && static_cast<qint64>(tableSize) > available) {
				throw std::runtime_error("OpenType table extends past the end of the container.");
			}
			QByteArray contents(static_cast<int>(tableSize), '\0');
			if(tableSize && dataStream.readRawData(contents.data(), static_cast<int>(tableSize)) != static_cast<int>(tableSize)) {
				throw std::runtime_error("Truncated OpenType table data.");
			}
			if(tableSize) {
				openTypeTables.insert(QByteArray(tag, 4), contents);
			}
		}
	}
	dataStream >> charCount;
	this->type = static_cast<SDFType>(tmpType);
	this->distType = static_cast<DistanceType>(tmpDist);
	QMap<uint32_t,uint32_t> offsets;
	const bool legacySvgAdvances = (version == 1 && fontFamilyName == QStringLiteral("SVG"));
	for(uint32_t i = 0; i < charCount; ++i) {
		uint32_t k,v;
		dataStream >> k >> v;
		offsets.insert(k,v);
	}
	dataStream >> kerning;
	if(version >= 5) {
		readV5IndexData(dataStream, *this, version);
	}
	for(auto it = std::begin(offsets); it != std::end(offsets); ++it) {
		dataStream.device()->seek(it.value());
		StoredCharacter tmpChar;
		tmpChar.fromData(dataStream, version, legacySvgAdvances);
		storedCharacters.insert(it.key(),tmpChar);
	}
	if(version < 2 && bitmap_logical_size) {
		// Version 1 did not store ranges; reconstruct the nominal padding-based value.
		const float storedSize = static_cast<float>(bitmap_size ? bitmap_size : bitmap_logical_size);
		distanceRangeX = static_cast<float>(bitmap_padding) * storedSize / static_cast<float>(bitmap_logical_size);
		distanceRangeY = distanceRangeX;
	}
}

void PreprocessedFontFace::setImageFormat(const QByteArray& format)
{
	imageFormat.fill('\0');
	QByteArray normalized = format.trimmed().toUpper();
	if(normalized.isEmpty()) normalized = QByteArrayLiteral("PNG");
	const qsizetype bytesToCopy = std::min<qsizetype>(normalized.size(), static_cast<qsizetype>(imageFormat.size() - 1));
	std::copy_n(normalized.constData(), bytesToCopy, imageFormat.data());
}

QByteArray PreprocessedFontFace::imageFormatBytes() const
{
	const auto terminator = std::find(imageFormat.begin(), imageFormat.end(), '\0');
	return QByteArray(imageFormat.data(), std::distance(imageFormat.begin(), terminator));
}

void PreprocessedFontFace::repack(const QByteArray& newImageFormat, uint32_t newIntendedSize)
{
	QByteArray codec = newImageFormat.trimmed().toUpper();
	if(codec.isEmpty()) codec = imageFormatBytes();
	if(codec.isEmpty()) codec = QByteArrayLiteral("PNG");
	if(codec.size() > 7) codec = codec.left(7);

	const uint32_t oldStoredSize = bitmap_size ? bitmap_size : bitmap_logical_size;
	const uint32_t targetStoredSize = newIntendedSize ? newIntendedSize : oldStoredSize;
	if(targetStoredSize == 0) {
		throw std::runtime_error("Cannot repack a font face with an unknown stored size.");
	}

	for(auto it = std::begin(storedCharacters); it != std::end(storedCharacters); ++it) {
		if(it.value().sdf.isEmpty()) continue;
		QImage img = QImage::fromData(it.value().sdf);
		if(img.isNull() || img.width() != img.height()) {
			throw std::runtime_error(QStringLiteral("Failed to decode the SDF image of code point %1.").arg(it.key()).toStdString());
		}
		if(newIntendedSize && img.width() != static_cast<int>(newIntendedSize)) {
			img = img.scaled(static_cast<int>(newIntendedSize), static_cast<int>(newIntendedSize),
							 Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		}
		QByteArray bytes;
		QBuffer buff(&bytes);
		buff.open(QIODevice::WriteOnly);
		if(!img.save(&buff, codec.constData(), -1)) {
			throw std::runtime_error(QStringLiteral("Failed to encode the SDF image of code point %1 as %2.")
									 .arg(it.key()).arg(QString::fromLatin1(codec)).toStdString());
		}
		buff.close();
		it.value().sdf = bytes;
	}

	setImageFormat(codec);
	if(newIntendedSize && oldStoredSize && newIntendedSize != oldStoredSize) {
		const float ratio = static_cast<float>(newIntendedSize) / static_cast<float>(oldStoredSize);
		distanceRangeX *= ratio;
		distanceRangeY *= ratio;
	}
	bitmap_size = targetStoredSize;
}

void PreprocessedFontFace::outToFolder(const QString& pattern) const
{
	for(auto it = std::begin(storedCharacters); it != std::end(storedCharacters); ++it) {
		QFile fil(pattern.arg(it.key()));
		if(fil.open(QFile::WriteOnly)) {
			fil.write(it.value().sdf);
		}
	}
}

hb_face_t* PreprocessedFontFace::createHarfBuzzFace() const
{
	return HarfBuzzSupport::createFace(openTypeTables);
}

const StoredCharacter* PreprocessedFontFace::findGlyph(uint32_t glyphIndex) const
{
	auto extra = glyphCharacters.constFind(glyphIndex);
	if(extra != glyphCharacters.constEnd()) {
		return &extra.value();
	}
	auto codePoints = glyphToCodePoints.constFind(glyphIndex);
	if(codePoints != glyphToCodePoints.constEnd()) {
		for(uint32_t codePoint : codePoints.value()) {
			auto it = storedCharacters.constFind(codePoint);
			if(it != storedCharacters.constEnd()) return &it.value();
		}
	}
	if(glyphToCodePoints.isEmpty()) {
		// Manual/legacy-style v5 faces may set StoredCharacter::glyphIndex
		// without filling the reverse map.
		for(auto it = storedCharacters.constBegin(); it != storedCharacters.constEnd(); ++it) {
			if(it.value().glyphIndex == glyphIndex) return &it.value();
		}
	}
	return nullptr;
}


QDataStream &operator<<(QDataStream &stream, const PerCharacterKerning &processedFontFace) {
	stream << static_cast<uint32_t>(processedFontFace.size());
	for( auto it = std::begin(processedFontFace) ; it != std::end(processedFontFace) ; ++it ) {
		stream << it.key() << it.value();
	}
	return stream;
}
QDataStream &operator>>(QDataStream &stream, PerCharacterKerning &processedFontFace) {
	uint32_t rawSize;
	stream >> rawSize;
	for(uint32_t i = 0; i < rawSize; ++i) {
		uint32_t k;
		Vec2f v;
		stream >> k >> v;
		processedFontFace.insert(k,v);
	}
	return stream;
}
QDataStream &operator<<(QDataStream &stream, const KerningMap &processedFontFace) {
	stream << static_cast<uint32_t>(processedFontFace.size());
	for( auto it = std::begin(processedFontFace) ; it != std::end(processedFontFace) ; ++it ) {
		stream << it.key() << it.value();
	}
	return stream;
}
QDataStream &operator>>(QDataStream &stream, KerningMap &processedFontFace) {
	uint32_t rawSize;
	stream >> rawSize;
	for(uint32_t i = 0; i < rawSize; ++i) {
		uint32_t k;
		PerCharacterKerning v;
		stream >> k >> v;
		processedFontFace.insert(k,v);
	}
	return stream;
}

QDataStream& operator<<(QDataStream& stream, const PreprocessedFontFace& processedFontFace) {
	processedFontFace.toData(stream);
	return stream;
}

QDataStream& operator>>(QDataStream& stream, PreprocessedFontFace& processedFontFace) {
	processedFontFace.fromData(stream);
	return stream;
}
