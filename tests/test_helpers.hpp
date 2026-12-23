#ifndef FONTPACKER_TEST_HELPERS_HPP
#define FONTPACKER_TEST_HELPERS_HPP

#include "PreprocessedFontFace.hpp"
#include "StoredCharacter.hpp"
#include "StoredVectorImage.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QDataStream>

namespace test {

inline StoredCharacter makeGlyph(float advanceX = 12.75f, float advanceY = 0.25f)
{
	StoredCharacter glyph{};
	glyph.valid = true;
	glyph.width = 10;
	glyph.height = 12;
	glyph.bearing_x = -2;
	glyph.bearing_y = 9;
	glyph.advance_x = advanceX;
	glyph.advance_y = advanceY;
	glyph.metricWidth = 10.0f;
	glyph.metricHeight = 12.0f;
	glyph.horiBearingX = 0.5f;
	glyph.horiBearingY = 12.0f;
	glyph.horiAdvance = advanceX;
	glyph.vertBearingX = 1.0f;
	glyph.vertBearingY = 2.0f;
	glyph.vertAdvance = 13.0f;
	glyph.sdf = QByteArray::fromHex("010203");
	return glyph;
}

inline PreprocessedFontFace makeFace(uint32_t version = 3, const QString& family = QStringLiteral("Test"))
{
	PreprocessedFontFace face;
	face.version = version;
	face.fontFamilyName = family;
	face.type = SDF;
	face.distType = Euclidean;
	face.bitmap_size = 16;
	face.bitmap_logical_size = 64;
	face.bitmap_padding = 8;
	face.hasVert = false;
	face.setImageFormat(QByteArrayLiteral("PNG"));
	face.ascender = 52.0f;
	face.descender = -14.0f;
	face.faceHeight = 65.0f;
	face.maxAdvance = 105.0f;
	face.unitsPerEm = 2048;
	face.distanceRangeX = 2.5f;
	face.distanceRangeY = 2.0f;
	face.encodingFlags = StoredVectorImage::EncodingInverted | StoredVectorImage::EncodingGammaCorrected;
	face.midpointAdjustment = 1.25f;
	face.storedCharacters.insert(0x41, makeGlyph());
	PerCharacterKerning pairs;
	pairs.insert(0x42, {1.5f, -0.25f});
	face.kerning.insert(0x41, pairs);
	return face;
}

inline PreprocessedFontFace makeExtendedFace()
{
	PreprocessedFontFace face = makeFace(5);
	face.styleName = QStringLiteral("Book");
	face.postScriptName = QStringLiteral("Test-Book");
	face.styleFlags = 1;
	face.numGlyphs = 128;
	face.faceFlags = 0x1234;
	face.weightClass = 700;
	face.widthClass = 5;
	face.charmapPlatformId = 3;
	face.charmapEncodingId = 1;
	face.charmapEncoding = 0x554E4943;
	face.bboxMinX = -12.0f;
	face.bboxMinY = -24.0f;
	face.bboxMaxX = 100.0f;
	face.bboxMaxY = 90.0f;
	face.underlinePosition = -6.0f;
	face.underlineThickness = 2.5f;
	face.maxAdvanceWidth = 120.0f;
	face.maxAdvanceHeight = 150.0f;
	face.xHeight = 30.0f;
	face.capHeight = 42.0f;
	face.strikeoutPosition = 20.0f;
	face.strikeoutSize = 3.0f;
	face.subscriptXSize = 4.0f;
	face.subscriptYSize = 5.0f;
	face.subscriptXOffset = 1.0f;
	face.subscriptYOffset = -2.0f;
	face.superscriptXSize = 6.0f;
	face.superscriptYSize = 7.0f;
	face.superscriptXOffset = 8.0f;
	face.superscriptYOffset = 9.0f;
	face.caretRise = 1.5f;
	face.caretRun = 2.5f;
	face.caretOffset = 3.5f;
	face.horizontalLineGap = 4.5f;
	face.verticalLineGap = 5.5f;
	face.horizontalClippingAscent = 6.5f;
	face.horizontalClippingDescent = 7.5f;
	face.verticalAscender = 8.5f;
	face.verticalDescender = -9.5f;

	face.variationAxes.append(VariationAxis{QByteArrayLiteral("wght"), QStringLiteral("Weight"), 100.0f, 400.0f, 900.0f, 1});
	face.namedInstances.append(NamedInstance{QStringLiteral("Bold"), QStringLiteral("Test-Bold"), {700.0f}});
	face.localizedNames.append(LocalizedName{1, QStringLiteral("en"), QStringLiteral("Test")});
	face.localizedNames.append(LocalizedName{2, QStringLiteral("hu"), QStringLiteral("Teszt")});
	face.bitmapStrikes.append(BitmapStrike{12.0f, 13.0f, 8.0f, 14.0f, 9.5f});
	face.trackKerning.append(TrackKerningSample{-1.0f, -0.5f});
	face.variationSelectorGlyphs.insert(0xFE0F, {{0x2764, 42}});
	face.codePointToGlyphIndex.insert(0x41, 5);
	face.glyphToCodePoints.insert(5, {0x41, 0x61});

	StoredCharacter glyph = makeGlyph();
	glyph.glyphIndex = 5;
	glyph.linearHoriAdvance = 12.5f;
	glyph.linearVertAdvance = 0.5f;
	glyph.inkMinX = -1.0f;
	glyph.inkMinY = 0.0f;
	glyph.inkMaxX = 9.0f;
	glyph.inkMaxY = 10.0f;
	glyph.glyphName = QStringLiteral("A");
	face.storedCharacters.insert(0x41, glyph);

	StoredCharacter extra = makeGlyph();
	extra.glyphIndex = 7;
	extra.glyphName = QStringLiteral("fi");
	extra.inkMinX = 0.0f;
	extra.inkMinY = 0.0f;
	extra.inkMaxX = 15.0f;
	extra.inkMaxY = 11.0f;
	extra.sdf = QByteArray::fromHex("0405");
	face.glyphCharacters.insert(7, extra);
	return face;
}

inline QByteArray fontToBinary(const PreprocessedFontFace& face)
{
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	face.toData(stream);
	buffer.close();
	return bytes;
}

inline PreprocessedFontFace fontFromBinary(QByteArray bytes)
{
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::ReadOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	PreprocessedFontFace face;
	face.fromData(stream);
	return face;
}

inline QByteArray glyphToBinary(const StoredCharacter& glyph, uint32_t version)
{
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	glyph.toData(stream, version);
	buffer.close();
	return bytes;
}

inline StoredCharacter glyphFromBinary(QByteArray bytes, uint32_t version)
{
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::ReadOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	StoredCharacter glyph;
	glyph.fromData(stream, version);
	return glyph;
}

inline QByteArray vectorToBinary(const StoredVectorImage& image)
{
	QByteArray bytes;
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::WriteOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	image.toData(stream);
	buffer.close();
	return bytes;
}

inline StoredVectorImage vectorFromBinary(QByteArray bytes)
{
	QBuffer buffer(&bytes);
	buffer.open(QIODevice::ReadOnly);
	QDataStream stream(&buffer);
	stream.setVersion(QDataStream::Qt_4_0);
	stream.setByteOrder(QDataStream::BigEndian);
	StoredVectorImage image;
	image.fromData(stream);
	return image;
}

}

#endif
