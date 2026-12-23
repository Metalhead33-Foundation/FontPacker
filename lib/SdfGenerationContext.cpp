/**
 * @file SdfGenerationContext.cpp
 * @brief Implementation of base SDF generation context.
 * 
 * Implements common functionality for SDF generation:
 * - Font processing (FreeType integration)
 * - SVG processing (svgtiny integration)
 * - Outline and bitmap glyph processing
 * - Image downsampling utilities
 * - FreeType outline decomposition callbacks
 */

#include "RGBA8888.hpp"
#include "SdfGenerationContext.hpp"
#include "HarfBuzzSupport.hpp"
#include <memory>
#include <stdexcept>
#include <QTextStream>
#include <cstdint>
#include <QBuffer>
#include <QBitArray>
#include <QSet>
#include <cctype>
#include <algorithm>
#include <freetype/ftbbox.h>
#include <freetype/tttables.h>
extern "C" {
#include <svgtiny.h>
}

/*
	static int Outline_MoveToFunc(const FT_Vector* to, void* user);
	static int Outline_LineToFunc(const FT_Vector* to, void* user );
	static int Outline_ConicToFunc(const FT_Vector* control, const FT_Vector*  to, void* user);
	static int Outline_CubicToFunc(const FT_Vector* control1, const FT_Vector* control2, const FT_Vector* to, void* user);

	FT_Outline_MoveToFunc   move_to;
	FT_Outline_LineToFunc   line_to;
	FT_Outline_ConicToFunc  conic_to;
	FT_Outline_CubicToFunc  cubic_to;

	int                     shift;
	FT_Pos                  delta;
*/
FT_Outline_Funcs outlineFuncs {
	.move_to = SdfGenerationContext::Outline_MoveToFunc,
	.line_to = SdfGenerationContext::Outline_LineToFunc,
	.conic_to = SdfGenerationContext::Outline_ConicToFunc,
	.cubic_to = SdfGenerationContext::Outline_CubicToFunc,
	.shift = 0,
	.delta = 0
};



static uint32_t nextPowerOf2(uint32_t n) {
	if (n == 0) return 1;
	int k = 31 - __builtin_clz(n);  // Highest bit position
	if (n & (n - 1)) return 1U << (k + 1);  // Not a power of 2, shift up
	return 1U << k;  // Already a power of 2
}

using SvgDiagramPtr = std::unique_ptr<svgtiny_diagram, decltype(&svgtiny_free)>;

static SvgDiagramPtr parseSvgDiagram(const QByteArray& buff)
{
	SvgDiagramPtr diagram(svgtiny_create(), svgtiny_free);
	if(!diagram) throw std::runtime_error("Failed to allocate SVG parser.");
	svgtiny_code code = svgtiny_parse(diagram.get(), buff.data(), buff.size(), "file:///tmp/FontPacker.svg", -1, -1);
	switch(code) {
		case svgtiny_OK: break;
		case svgtiny_OUT_OF_MEMORY: throw std::runtime_error("Out of memory!");
		case svgtiny_LIBDOM_ERROR: throw std::runtime_error("LibDOM error!");
		case svgtiny_NOT_SVG: throw std::runtime_error("This is not an SVG!");
		case svgtiny_SVG_ERROR: throw std::runtime_error("SVG error!");
		default: throw std::runtime_error("Unknown SVG parser error!");
	}
	return diagram;
}

static QImage downsampleImageForArgs(const QImage& img, const SDFGenerationArguments& args)
{
	return args.maximizeInsteadOfAverage
			   ? SdfGenerationContext::dowsanmpleImageByMaxing(img)
			   : SdfGenerationContext::downsampleImageByAveraging(img);
}

static void downsampleToIntendedSize(QImage& img, const SDFGenerationArguments& args)
{
	if(!args.intendedSize) return;
	if(!args.internalProcessSize) throw std::runtime_error("Internal processing size must be greater than zero.");
	const unsigned powerOfTwoTarget = nextPowerOf2(args.intendedSize);
	const int steps = std::max(0, __builtin_clz(powerOfTwoTarget) - __builtin_clz(args.internalProcessSize));
	for(int i = 0; i < steps; ++i) {
		img = downsampleImageForArgs(img, args);
	}
	if(img.width() != static_cast<int>(args.intendedSize)) {
		img = img.scaled(args.intendedSize,args.intendedSize,Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	}
}

static QByteArray encodeSdfImage(QImage img, const SDFGenerationArguments& args)
{
	if(args.type == SDFType::MSDF) img = img.convertToFormat(QImage::Format_RGB888);
	QByteArray bytes;
	QBuffer buff(&bytes);
	buff.open(QIODevice::WriteOnly);
	if(!img.save(&buff, args.imageFormat.constData(), -1)) throw std::runtime_error("Failed to save image!");
	buff.close();
	return bytes;
}

static float effectiveDistanceRange(uint32_t samplesToCheck, const SDFGenerationArguments& args, uint32_t actualSize)
{
	const float processingRange = static_cast<float>(samplesToCheck ? samplesToCheck / 2 : args.padding);
	if(!args.internalProcessSize) return processingRange;
	return processingRange * (static_cast<float>(actualSize) / static_cast<float>(args.internalProcessSize));
}

static uint32_t vectorEncodingFlags(const SDFGenerationArguments& args)
{
	uint32_t flags = 0;
	if(args.invert) flags |= StoredVectorImage::EncodingInverted;
	if(args.gammaCorrect) flags |= StoredVectorImage::EncodingGammaCorrected;
	if(args.maximizeInsteadOfAverage) flags |= StoredVectorImage::EncodingMaximizedDownsample;
	if(args.midpointAdjustment.has_value()) flags |= StoredVectorImage::EncodingHasMidpointAdjustment;
	return flags;
}

double SdfGenerationContext::convert26_6ToDouble(int32_t fixedPointValue) {
	// Extract the integer part by shifting right by 6 bits
	int32_t integerPart = fixedPointValue >> 6;

	// Extract the fractional part by masking the lower 6 bits
	int32_t fractionalPart = fixedPointValue & 0x3F; // 0x3F is 00111111 in binary

	// Convert the fractional part to a double
	double fractionalValue = static_cast<double>(fractionalPart) / 64.0;

	// Combine the integer and fractional parts
	double result = static_cast<double>(integerPart) + fractionalValue;

	return result;
}
double SdfGenerationContext::convert16_16ToDouble(int32_t fixedPointValue) {
	// Extract the integer part by shifting right by 16 bits
	int32_t integerPart = fixedPointValue >> 16;

	// Extract the fractional part by masking the lower 16 bits
	int32_t fractionalPart = fixedPointValue & 0xFFFF;

	// Convert the fractional part to a double
	double fractionalValue = static_cast<double>(fractionalPart) / 65536.0;

	// Combine the integer and fractional parts
	double result = static_cast<double>(integerPart) + fractionalValue;

	return result;
}

int SdfGenerationContext::Outline_MoveToFunc(const FT_Vector* to, void* user)
{
	SdfGenerationContext* ctx = static_cast<SdfGenerationContext*>(user);
	glm::fvec2 toConverted(convert26_6ToDouble(to->x), convert26_6ToDouble(to->y));
	return ctx->decompositionContext.moveTo(toConverted);
}

int SdfGenerationContext::Outline_LineToFunc(const FT_Vector* to, void* user)
{
	SdfGenerationContext* ctx = static_cast<SdfGenerationContext*>(user);
	glm::fvec2 toConverted(convert26_6ToDouble(to->x), convert26_6ToDouble(to->y));
	return ctx->decompositionContext.lineTo(toConverted);
}

int SdfGenerationContext::Outline_ConicToFunc(const FT_Vector* control, const FT_Vector* to, void* user)
{
	SdfGenerationContext* ctx = static_cast<SdfGenerationContext*>(user);
	glm::fvec2 controlConverted(convert26_6ToDouble(control->x), convert26_6ToDouble(control->y));
	glm::fvec2 toConverted(convert26_6ToDouble(to->x), convert26_6ToDouble(to->y));
	return ctx->decompositionContext.conicTo(controlConverted, toConverted);
}

int SdfGenerationContext::Outline_CubicToFunc(const FT_Vector* control1, const FT_Vector* control2, const FT_Vector* to, void* user)
{
	SdfGenerationContext* ctx = static_cast<SdfGenerationContext*>(user);
	glm::fvec2 control1Converted(convert26_6ToDouble(control1->x), convert26_6ToDouble(control1->y));
	glm::fvec2 control2Converted(convert26_6ToDouble(control2->x), convert26_6ToDouble(control2->y));
	glm::fvec2 toConverted(convert26_6ToDouble(to->x), convert26_6ToDouble(to->y));
	return ctx->decompositionContext.cubicTo(control1Converted, control2Converted, toConverted);
}

SdfGenerationContext::SdfGenerationContext() {
	auto error = FT_Init_FreeType( &library );
	if ( error ) {
		throw std::runtime_error("An error occurred during library initialization!");
	}
}

SdfGenerationContext::~SdfGenerationContext()
{
	FT_Done_FreeType( library );
}

uint8_t round4Num(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	uint32_t sum = static_cast<uint32_t>(r) + static_cast<uint32_t>(g) + static_cast<uint32_t>(b) + static_cast<uint32_t>(a);
	return static_cast<uint8_t>( (sum + 2) / 4 );
}

QImage SdfGenerationContext::downsampleImageByAveraging(const QImage& src)
{
	QImage toReturn(src.width() / 2, src.height() / 2, src.format());
	if(src.format() == QImage::Format_Grayscale8) {
		for( int y = 0; y < toReturn.height(); ++y ) {
			uchar* outputScanline = toReturn.scanLine(y);
			const uchar* inputScanline0 = src.scanLine(y*2);
			const uchar* inputScanline1 = src.scanLine( (y*2)+1 );
			for ( int x = 0; x < toReturn.width() ; ++x ) {  // Fixed: ++x instead of ++y
				uchar& output = outputScanline[x];
				uchar in00 = inputScanline0[x*2];
				uchar in01 = inputScanline0[(x*2)+1];
				uchar in10 = inputScanline1[x*2];
				uchar in11 = inputScanline1[(x*2)+1];
				output = round4Num(in00,in01,in10,in11);
			}
		}
	} else if (src.format() == QImage::Format_RGBA8888) {
		for( int y = 0; y < toReturn.height(); ++y ) {
			RGBA8888* outputScanline = reinterpret_cast<RGBA8888*>(toReturn.scanLine(y));
			const RGBA8888* inputScanline0 = reinterpret_cast<const RGBA8888*>(src.scanLine(y*2));
			const RGBA8888* inputScanline1 = reinterpret_cast<const RGBA8888*>(src.scanLine((y*2)+1));

			for ( int x = 0; x < toReturn.width() ; ++x ) {
				const RGBA8888& in00 = inputScanline0[x*2];
				const RGBA8888& in01 = inputScanline0[(x*2)+1];
				const RGBA8888& in10 = inputScanline1[x*2];
				const RGBA8888& in11 = inputScanline1[(x*2)+1];

				// Average components
				RGBA8888 top = in00.averageWith(in01);
				RGBA8888 bottom = in10.averageWith(in11);
				outputScanline[x] = top.averageWith(bottom);
			}
		}
	}
	return toReturn;
}

QImage SdfGenerationContext::dowsanmpleImageByMaxing(const QImage& src)
{
	QImage toReturn(src.width() / 2, src.height() / 2, src.format());
	if(src.format() == QImage::Format_Grayscale8) {
		for( int y = 0; y < toReturn.height(); ++y ) {
			uchar* outputScanline = toReturn.scanLine(y);
			const uchar* inputScanline0 = src.scanLine(y*2);
			const uchar* inputScanline1 = src.scanLine( (y*2)+1 );
			for ( int x = 0; x < toReturn.width() ; ++x ) {  // Fixed: ++x instead of ++y
				uchar& output = outputScanline[x];
				uchar in00 = inputScanline0[x*2];
				uchar in01 = inputScanline0[(x*2)+1];
				uchar in10 = inputScanline1[x*2];
				uchar in11 = inputScanline1[(x*2)+1];
				output = std::max( std::max(in00,in01), std::max(in10,in11) );
			}
		}
	} else if (src.format() == QImage::Format_RGBA8888) {
		for( int y = 0; y < toReturn.height(); ++y ) {
			RGBA8888* outputScanline = reinterpret_cast<RGBA8888*>(toReturn.scanLine(y));
			const RGBA8888* inputScanline0 = reinterpret_cast<const RGBA8888*>(src.scanLine(y*2));
			const RGBA8888* inputScanline1 = reinterpret_cast<const RGBA8888*>(src.scanLine((y*2)+1));

			for ( int x = 0; x < toReturn.width() ; ++x ) {
				const RGBA8888& in00 = inputScanline0[x*2];
				const RGBA8888& in01 = inputScanline0[(x*2)+1];
				const RGBA8888& in10 = inputScanline1[x*2];
				const RGBA8888& in11 = inputScanline1[(x*2)+1];

				// Max components
				RGBA8888 top = in00.maxWith(in01);
				RGBA8888 bottom = in10.maxWith(in11);
				outputScanline[x] = top.maxWith(bottom);
			}
		}
	}
	return toReturn;
}

void SdfGenerationContext::processOutlineGlyph(StoredCharacter& output, FT_GlyphSlot glyphSlot, const SDFGenerationArguments& args)
{
	output.valid = true;
	decompositionContext.clear();
	output.width = glyphSlot->bitmap.width;
	output.height = glyphSlot->bitmap.rows;
	output.bearing_x = glyphSlot->bitmap_left;
	output.bearing_y = glyphSlot->bitmap_top;
	output.advance_x = static_cast<float>(convert26_6ToDouble(glyphSlot->advance.x));
	output.advance_y = static_cast<float>(convert26_6ToDouble(glyphSlot->advance.y));
	output.metricWidth = convert26_6ToDouble(glyphSlot->metrics.width);
	output.metricHeight = convert26_6ToDouble(glyphSlot->metrics.height);
	output.horiBearingX = convert26_6ToDouble(glyphSlot->metrics.horiBearingX);
	output.horiBearingY = convert26_6ToDouble(glyphSlot->metrics.horiBearingY);
	output.horiAdvance = convert26_6ToDouble(glyphSlot->metrics.horiAdvance);
	output.vertBearingX = convert26_6ToDouble(glyphSlot->metrics.vertBearingX);
	output.vertBearingY = convert26_6ToDouble(glyphSlot->metrics.vertBearingY);
	output.vertAdvance = convert26_6ToDouble(glyphSlot->metrics.vertAdvance);
	output.inkMinX = output.inkMinY = output.inkMaxX = output.inkMaxY = 0.0f;
	if(glyphSlot->outline.n_points) {
		FT_BBox bbox{};
		if(FT_Outline_Get_BBox(&glyphSlot->outline, &bbox) == 0) {
			output.inkMinX = static_cast<float>(bbox.xMin) / 64.0f;
			output.inkMinY = static_cast<float>(bbox.yMin) / 64.0f;
			output.inkMaxX = static_cast<float>(bbox.xMax) / 64.0f;
			output.inkMaxY = static_cast<float>(bbox.yMax) / 64.0f;
		}
	}
	auto orientation = FT_Outline_Get_Orientation(&glyphSlot->outline);
	FT_Outline_Decompose(&glyphSlot->outline,&outlineFuncs,this);
	decompositionContext.closeShape();
	decompositionContext.makeShapeIdsSigend( orientation != FT_ORIENTATION_TRUETYPE);
	decompositionContext.orientContours();
	processOutlineGlyphEnd(output, args);
}

void SdfGenerationContext::processOutlineGlyphEnd(StoredCharacter& output, const SDFGenerationArguments& args, bool flipY)
{
	// The fit must use the FreeType metric box, not the outline bounds. Copy the
	// fields into doubles first, otherwise C++ prefers the bounds-capturing
	// `float&` overload and overwrites the metrics with min/max values.
	const double metricWidth = output.metricWidth;
	const double metricHeight = output.metricHeight;
	const double horiBearingX = output.horiBearingX;
	const double horiBearingY = output.horiBearingY;
	if(metricWidth <= 0.0 || metricHeight <= 0.0) {
		throw std::runtime_error("Glyph metrics are empty or degenerate.");
	}
	decompositionContext.translateToNewSize(args.internalProcessSize,args.internalProcessSize,args.padding,args.padding, metricWidth, metricHeight, horiBearingX, horiBearingY, flipY);
	if(args.msdfgenColouring) decompositionContext.assignColoursMsdfgen();
	else decompositionContext.assignColours();

	QImage img = produceOutlineSdf(decompositionContext, args);

	downsampleToIntendedSize(img, args);
	output.sdf = encodeSdfImage(img, args);
}

void SdfGenerationContext::processOutlineGlyphEnd(StoredVectorImage& output, const SDFGenerationArguments& args, bool flipY)
{
	output.version = StoredVectorImage::CURRENT_VERSION;
	output.processingSize = args.internalProcessSize;
	output.padding = args.padding;
	output.type = args.type;
	output.distType = args.distType;
	output.setImageFormat(args.imageFormat);
	output.mipmaps.clear();
	decompositionContext.translateToNewSize(args.internalProcessSize,args.internalProcessSize,args.padding,args.padding, output.minX, output.maxX, output.minY, output.maxY, flipY);
	if(args.msdfgenColouring) decompositionContext.assignColoursMsdfgen();
	else decompositionContext.assignColours();

	QImage img = produceOutlineSdf(decompositionContext, args);
	downsampleToIntendedSize(img, args);

	output.actualSize = static_cast<uint32_t>(img.width());
	output.distanceRangeX = effectiveDistanceRange(args.samples_to_check_x, args, output.actualSize);
	output.distanceRangeY = effectiveDistanceRange(args.samples_to_check_y, args, output.actualSize);
	output.encodingFlags = vectorEncodingFlags(args);
	output.midpointAdjustment = args.midpointAdjustment.value_or(1.0f);

	while(true) {
		output.mipmaps.push_back(encodeSdfImage(img, args));
		if(!args.createMipmaps || img.width() <= 1 || img.height() <= 1) break;
		img = downsampleImageForArgs(img, args);
	}
}

QImage SdfGenerationContext::producePaddedVariantOfImage(const QImage& glyph, unsigned padding) {
	const unsigned width_padded = glyph.width() + (padding*2);
	const  unsigned height_padded = glyph.height() + (padding*2);
	QImage img(width_padded,height_padded,QImage::Format_Grayscale8);
	img.fill(0);
	for(unsigned y = padding; y < height_padded-padding;++y) {
		uchar* row = img.scanLine(y);
		const uchar* inRow = glyph.scanLine(y-padding);
		memcpy(&row[padding],inRow,glyph.width());
	}
	return img;
}
QBitArray SdfGenerationContext::producePaddedVariant1bit(const QImage& glyph, unsigned padding) {
	const unsigned width_padded = glyph.width() + (padding*2);
	const  unsigned height_padded = glyph.height() + (padding*2);
	QBitArray newBits(width_padded * height_padded,false);
	for(unsigned y = padding; y < height_padded-padding; ++y) {
		const unsigned row_start = y*width_padded;
		const uchar* inRow = glyph.scanLine(y-padding);
		for(unsigned x = padding; x < width_padded-padding;++x) {
			const unsigned row_i = row_start + x;
			newBits.setBit(row_i,inRow[x-padding] >= 128);
		}
	}
	return newBits;
}

QImage SdfGenerationContext::FTBitmap2QImage(const FT_Bitmap_& bitmap, unsigned intended_width, unsigned intended_height) {
	QImage toReturn(bitmap.width,bitmap.rows,QImage::Format_Grayscale8);
	for(unsigned y = 0; y < bitmap.rows; ++y) {
		uchar* row = toReturn.scanLine(y);
		const uchar* inRow = &bitmap.buffer[(y)*bitmap.width];
		memcpy(row,inRow,bitmap.width);
	}
	if(intended_width && intended_height) {
		toReturn = toReturn.scaled(intended_width, intended_height, Qt::AspectRatioMode::IgnoreAspectRatio, Qt::TransformationMode::SmoothTransformation);
	} else if(intended_width) {
		toReturn = toReturn.scaledToWidth(intended_width, Qt::TransformationMode::SmoothTransformation);
	} else if(intended_height) {
		toReturn = toReturn.scaledToHeight(intended_height, Qt::TransformationMode::SmoothTransformation);
	}
	return toReturn;
}

void SdfGenerationContext::processBitmapGlyph(StoredCharacter& output, FT_GlyphSlot glyphSlot, const SDFGenerationArguments& args)
{
	auto error = FT_Render_Glyph( glyphSlot, FT_RENDER_MODE_NORMAL);
	if ( error ) {
		output.valid = false; // Will be removed after the fact.
		return;
	}

	const unsigned padding = args.padding;
	output.width = glyphSlot->bitmap.width;
	output.height = glyphSlot->bitmap.rows;
	output.bearing_x = glyphSlot->bitmap_left;
	output.bearing_y = glyphSlot->bitmap_top;
	output.advance_x = static_cast<float>(convert26_6ToDouble(glyphSlot->advance.x));
	output.advance_y = static_cast<float>(convert26_6ToDouble(glyphSlot->advance.y));

	output.metricWidth = convert26_6ToDouble(glyphSlot->metrics.width);
	output.metricHeight = convert26_6ToDouble(glyphSlot->metrics.height);
	output.horiBearingX = convert26_6ToDouble(glyphSlot->metrics.horiBearingX);
	output.horiBearingY = convert26_6ToDouble(glyphSlot->metrics.horiBearingY);
	output.horiAdvance = convert26_6ToDouble(glyphSlot->metrics.horiAdvance);
	output.vertBearingX = convert26_6ToDouble(glyphSlot->metrics.vertBearingX);
	output.vertBearingY = convert26_6ToDouble(glyphSlot->metrics.vertBearingY);
	output.vertAdvance = convert26_6ToDouble(glyphSlot->metrics.vertAdvance);
	output.inkMinX = static_cast<float>(glyphSlot->bitmap_left);
	output.inkMaxX = output.inkMinX + static_cast<float>(glyphSlot->bitmap.width);
	output.inkMaxY = static_cast<float>(glyphSlot->bitmap_top);
	output.inkMinY = output.inkMaxY - static_cast<float>(glyphSlot->bitmap.rows);

	if( glyphSlot->bitmap.rows <= 1 || glyphSlot->bitmap.width <= 1 ) {
		output.valid = true; // Technically valid, but will be empty.
		return;
	}
	output.valid = true;

	QImage oldImg = FTBitmap2QImage(glyphSlot->bitmap, args.internalProcessSize - (args.padding*2), args.internalProcessSize - (args.padding*2));
	oldImg = producePaddedVariantOfImage(oldImg, padding);
	QImage img = produceBitmapSdf(oldImg, args);

	downsampleToIntendedSize(img, args);
	output.sdf = encodeSdfImage(img, args);
}

void SdfGenerationContext::processFont(PreprocessedFontFace& output, const SDFGenerationArguments& args)
{
	output.version = PreprocessedFontFace::CURRENT_VERSION;
	output.type = args.type;
	output.distType = args.distType;
	output.bitmap_size = args.intendedSize ? args.intendedSize : args.internalProcessSize;
	output.bitmap_logical_size = args.internalProcessSize;
	output.bitmap_padding = args.padding;
	output.setImageFormat(args.imageFormat);
	output.distanceRangeX = effectiveDistanceRange(args.samples_to_check_x, args, output.bitmap_size);
	output.distanceRangeY = effectiveDistanceRange(args.samples_to_check_y, args, output.bitmap_size);
	output.encodingFlags = vectorEncodingFlags(args);
	output.midpointAdjustment = args.midpointAdjustment.value_or(1.0f);
	unsigned to_scale = args.internalProcessSize - args.padding;
	FT_Face face;
	auto fpath = args.font_path.toStdString();
	FT_Error error = FT_New_Face( library, fpath.c_str(), 0, &face );
	if ( error == FT_Err_Unknown_File_Format )
	{
		throw std::runtime_error("The font file could be opened and read, but it appears that its font format is unsupported.");
	}
	else if ( error )
	{
		throw std::runtime_error("Font file could not be read! Does it even exist?");
	}
	output.hasVert = FT_HAS_VERTICAL(face);
	output.fontFamilyName = QString::fromUtf8(face->family_name);
	// HarfBuzz reads the same font file so the container can carry the
	// OpenType tables needed for shaping, and so kerning can be produced from
	// the OpenType layout tables instead of only the legacy `kern` table.
	std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> hbFace(
		HarfBuzzSupport::openFaceFromFile(args.font_path), hb_face_destroy);
	if(hbFace) {
		output.openTypeTables = HarfBuzzSupport::extractTablesFromFace(hbFace.get());
	}
	error = FT_Set_Pixel_Sizes(face,to_scale,to_scale);
	if ( error ) {
		throw std::runtime_error("Failed to set character sizes.");
	}
	output.ascender = convert26_6ToDouble(face->size->metrics.ascender);
	output.descender = convert26_6ToDouble(face->size->metrics.descender);
	output.faceHeight = convert26_6ToDouble(face->size->metrics.height);
	output.maxAdvance = convert26_6ToDouble(face->size->metrics.max_advance);
	output.unitsPerEm = face->units_per_EM;

	const float pxPerUnit = face->units_per_EM > 0
		? static_cast<float>(to_scale) / static_cast<float>(face->units_per_EM)
		: 0.0f;
	const auto fontUnitsToPixels = [pxPerUnit](double fontUnits) -> float {
		return static_cast<float>(fontUnits * pxPerUnit);
	};
	output.styleName = face->style_name ? QString::fromUtf8(face->style_name) : QString();
	const char* postScriptName = FT_Get_Postscript_Name(face);
	output.postScriptName = postScriptName ? QString::fromUtf8(postScriptName) : QString();
	output.styleFlags = static_cast<uint32_t>(face->style_flags);
	output.numGlyphs = face->num_glyphs > 0 ? static_cast<uint32_t>(face->num_glyphs) : 0;
	output.faceFlags = static_cast<uint32_t>(face->face_flags);
	output.bboxMinX = fontUnitsToPixels(face->bbox.xMin);
	output.bboxMinY = fontUnitsToPixels(face->bbox.yMin);
	output.bboxMaxX = fontUnitsToPixels(face->bbox.xMax);
	output.bboxMaxY = fontUnitsToPixels(face->bbox.yMax);
	output.underlinePosition = fontUnitsToPixels(face->underline_position);
	output.underlineThickness = fontUnitsToPixels(face->underline_thickness);
	output.maxAdvanceWidth = fontUnitsToPixels(face->max_advance_width);
	output.maxAdvanceHeight = fontUnitsToPixels(face->max_advance_height);
	if(face->charmap) {
		output.charmapPlatformId = face->charmap->platform_id;
		output.charmapEncodingId = face->charmap->encoding_id;
		output.charmapEncoding = static_cast<uint32_t>(face->charmap->encoding);
	}
	if(const TT_OS2* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, ft_sfnt_os2))) {
		output.weightClass = os2->usWeightClass;
		output.widthClass = os2->usWidthClass;
	}
	for(int i = 0; i < face->num_fixed_sizes && face->available_sizes; ++i) {
		const FT_Bitmap_Size& size = face->available_sizes[i];
		BitmapStrike strike;
		strike.xPpem = static_cast<float>(size.x_ppem) / 64.0f;
		strike.yPpem = static_cast<float>(size.y_ppem) / 64.0f;
		strike.width = static_cast<float>(size.width);
		strike.height = static_cast<float>(size.height);
		strike.size = static_cast<float>(size.size) / 64.0f;
		output.bitmapStrikes.append(strike);
	}
	{
		const FT_Fixed pointSize = static_cast<FT_Fixed>(to_scale) << 16;
		bool anyTrack = false;
		for(int degree = -3; degree <= 3; ++degree) {
			FT_Fixed track = 0;
			if(FT_Get_Track_Kerning(face, pointSize, degree, &track) == 0) {
				TrackKerningSample sample;
				sample.degree = static_cast<float>(degree);
				sample.kerning = static_cast<float>(static_cast<double>(track) / 65536.0);
				output.trackKerning.append(sample);
				if(track != 0) anyTrack = true;
			}
		}
		if(!anyTrack) output.trackKerning.clear();
	}
	FT_Set_Transform(face,nullptr,nullptr);
	if ( error ) {
		throw std::runtime_error("Failed to set transform.");
	}
	if(hbFace) {
		const QMap<QByteArray, float> metrics = HarfBuzzSupport::extractTypographicMetrics(hbFace.get(), to_scale);
		const auto getMetric = [&metrics](const char* key, float fallback) -> float {
			const auto it = metrics.constFind(QByteArray(key, 4));
			return it != metrics.constEnd() ? it.value() : fallback;
		};
		output.xHeight = getMetric("xhgt", 0.0f);
		output.capHeight = getMetric("cpht", 0.0f);
		output.strikeoutPosition = getMetric("stro", 0.0f);
		output.strikeoutSize = getMetric("strs", 0.0f);
		output.underlinePosition = getMetric("undo", output.underlinePosition);
		output.underlineThickness = getMetric("unds", output.underlineThickness);
		output.subscriptXSize = getMetric("sbxs", 0.0f);
		output.subscriptYSize = getMetric("sbys", 0.0f);
		output.subscriptXOffset = getMetric("sbxo", 0.0f);
		output.subscriptYOffset = getMetric("sbyo", 0.0f);
		output.superscriptXSize = getMetric("spxs", 0.0f);
		output.superscriptYSize = getMetric("spys", 0.0f);
		output.superscriptXOffset = getMetric("spxo", 0.0f);
		output.superscriptYOffset = getMetric("spyo", 0.0f);
		output.caretRise = getMetric("hcrs", 0.0f);
		output.caretRun = getMetric("hcrn", 0.0f);
		output.caretOffset = getMetric("hcof", 0.0f);
		output.horizontalLineGap = getMetric("hlgp", 0.0f);
		output.verticalLineGap = getMetric("vlgp", 0.0f);
		output.horizontalClippingAscent = getMetric("hcla", 0.0f);
		output.horizontalClippingDescent = getMetric("hcld", 0.0f);
		output.verticalAscender = getMetric("vasc", 0.0f);
		output.verticalDescender = getMetric("vdsc", 0.0f);
		HarfBuzzSupport::extractVariationData(hbFace.get(), output.variationAxes, output.namedInstances);
		output.localizedNames = HarfBuzzSupport::extractLocalizedNames(hbFace.get());
		output.variationSelectorGlyphs = HarfBuzzSupport::extractVariationSelectorGlyphs(hbFace.get());
	}
	auto minChar = args.char_min;
	auto maxChar = args.char_max;

	const auto fillGlyphMetadata = [&face](StoredCharacter& glyph, uint32_t glyphIndex) {
		glyph.glyphIndex = glyphIndex;
		glyph.linearHoriAdvance = static_cast<float>(static_cast<double>(face->glyph->linearHoriAdvance) / 65536.0);
		glyph.linearVertAdvance = static_cast<float>(static_cast<double>(face->glyph->linearVertAdvance) / 65536.0);
		if(FT_HAS_GLYPH_NAMES(face)) {
			char nameBuffer[256] = {};
			if(FT_Get_Glyph_Name(face, glyphIndex, nameBuffer, sizeof(nameBuffer)) == 0 && nameBuffer[0]) {
				glyph.glyphName = QString::fromLatin1(nameBuffer);
			}
		}
	};

	QMap<uint32_t,uint32_t> charcodeToGlyphIndex;
	QSet<uint32_t> coveredGlyphs;
	for(uint32_t charcode = minChar; charcode < maxChar; ++charcode) {
		auto glyph_index = FT_Get_Char_Index( face, charcode );
		if(glyph_index) {
			error = FT_Load_Glyph(face,glyph_index,FT_LOAD_NO_BITMAP);
			if ( error ) throw std::runtime_error("Failed to load glyph.");
			StoredCharacter strdChr{};
			if( (face->glyph->outline.n_contours && face->glyph->outline.n_points) && !args.forceRaster ) {
				processOutlineGlyph(strdChr,face->glyph, args);
			} else {
				processBitmapGlyph(strdChr,face->glyph, args);
			}
			if(strdChr.valid) {
				fillGlyphMetadata(strdChr, static_cast<uint32_t>(glyph_index));
				output.storedCharacters.insert(charcode, strdChr);
				charcodeToGlyphIndex.insert(charcode,glyph_index);
				output.codePointToGlyphIndex.insert(charcode, static_cast<uint32_t>(glyph_index));
				output.glyphToCodePoints[static_cast<uint32_t>(glyph_index)].append(charcode);
				coveredGlyphs.insert(static_cast<uint32_t>(glyph_index));
			}
		}
	}

	{
		uint32_t glyphStart = 0;
		uint32_t glyphEnd = 0;
		const uint32_t numGlyphs = face->num_glyphs > 0 ? static_cast<uint32_t>(face->num_glyphs) : 0;
		if(args.allGlyphs) {
			glyphStart = 0;
			glyphEnd = numGlyphs;
		} else if(args.glyph_max > args.glyph_min) {
			glyphStart = args.glyph_min;
			glyphEnd = std::min(args.glyph_max, numGlyphs);
		}
		for(uint32_t glyphIndex = glyphStart; glyphIndex < glyphEnd; ++glyphIndex) {
			if(coveredGlyphs.contains(glyphIndex)) continue;
			error = FT_Load_Glyph(face, glyphIndex, FT_LOAD_NO_BITMAP);
			if(error) continue;
			StoredCharacter strdChr{};
			if( (face->glyph->outline.n_contours && face->glyph->outline.n_points) && !args.forceRaster ) {
				processOutlineGlyph(strdChr, face->glyph, args);
			} else {
				processBitmapGlyph(strdChr, face->glyph, args);
			}
			if(!strdChr.valid) continue;
			fillGlyphMetadata(strdChr, glyphIndex);
			output.glyphCharacters.insert(glyphIndex, strdChr);
			coveredGlyphs.insert(glyphIndex);
		}
	}


	if( hbFace && HarfBuzzSupport::hasKerningInfo(hbFace.get()) )
	{
		// HarfBuzz applies the full OpenType positioning model (GPOS, legacy
		// kern and AAT), so fonts that only carry GPOS kerning are covered too.
		output.kerning = HarfBuzzSupport::computeKerning(hbFace.get(), charcodeToGlyphIndex, to_scale);
	}
	else if( FT_HAS_KERNING(face) )
	{
		FT_Vector kernVector;
		for( auto it = std::begin(charcodeToGlyphIndex); it != std::end(charcodeToGlyphIndex); ++it) {
			PerCharacterKerning tmpKern;
			for( auto zt = std::begin(charcodeToGlyphIndex); zt != std::end(charcodeToGlyphIndex); ++zt) {
				auto gotKerning = FT_Get_Kerning(face, it.value(), zt.value(), FT_KERNING_DEFAULT, &kernVector);
				if(!gotKerning && (kernVector.x || kernVector.y)) {
					Vec2f tmpVec;
					tmpVec.first = convert26_6ToDouble(kernVector.x);
					tmpVec.second = convert26_6ToDouble(kernVector.y);
					tmpKern.insert(zt.key(),tmpVec);
				}
			}
			if(tmpKern.size()) output.kerning.insert(it.key(),tmpKern);
		}
	}
	FT_Done_Face(face);
}

void SdfGenerationContext::processSvg(PreprocessedFontFace& output, const QByteArray& buff, const SDFGenerationArguments& args)
{
	SvgDiagramPtr diagram = parseSvgDiagram(buff);
	if(diagram->width <= 0 || diagram->height <= 0) {
		throw std::runtime_error("SVG viewport has zero size.");
	}
	output.version = PreprocessedFontFace::CURRENT_VERSION;
	output.type = args.type;
	output.distType = args.distType;
	output.bitmap_size = args.intendedSize ? args.intendedSize : args.internalProcessSize;
	output.bitmap_logical_size = args.internalProcessSize;
	output.bitmap_padding = args.padding;
	output.setImageFormat(args.imageFormat);
	output.distanceRangeX = effectiveDistanceRange(args.samples_to_check_x, args, output.bitmap_size);
	output.distanceRangeY = effectiveDistanceRange(args.samples_to_check_y, args, output.bitmap_size);
	output.encodingFlags = vectorEncodingFlags(args);
	output.midpointAdjustment = args.midpointAdjustment.value_or(1.0f);
	output.hasVert = false;
	output.fontFamilyName = QStringLiteral("SVG");
	output.ascender = diagram->height;
	output.descender = 0.0f;
	output.faceHeight = diagram->height;
	output.maxAdvance = diagram->width;
	output.unitsPerEm = diagram->height;
	switch (args.svgTreatment) {
		case SeparateShapes: {
			bool isFirstShape = true;
			for (unsigned int i = 0; i != diagram->shape_count; i++) {
				StoredCharacter storedChar;
				storedChar.width = diagram->width;
				storedChar.height = diagram->height;
				storedChar.bearing_x = 0;
				storedChar.bearing_y = 0;
				storedChar.advance_x = static_cast<float>(diagram->width);
				storedChar.advance_y = static_cast<float>(diagram->height);
				storedChar.metricWidth = storedChar.width;
				storedChar.metricHeight = storedChar.height;
				storedChar.horiBearingX = 0;
				storedChar.horiBearingY = storedChar.height;
				storedChar.horiAdvance = diagram->width;
				storedChar.vertBearingX = diagram->width;
				storedChar.vertBearingY = 0;
				storedChar.vertAdvance = diagram->height;
				storedChar.inkMinX = 0.0f;
				storedChar.inkMinY = 0.0f;
				storedChar.inkMaxX = static_cast<float>(diagram->width);
				storedChar.inkMaxY = static_cast<float>(diagram->height);
				processSvgShape(storedChar, diagram->shape[i], args, isFirstShape);
				output.storedCharacters.insert(i, storedChar);
			}
			break;
		}
		case ShapesAllInOne: {
			StoredCharacter storedChar;
			storedChar.width = diagram->width;
			storedChar.height = diagram->height;
			storedChar.bearing_x = 0;
			storedChar.bearing_y = 0;
			storedChar.advance_x = static_cast<float>(diagram->width);
			storedChar.advance_y = static_cast<float>(diagram->height);
			storedChar.metricWidth = storedChar.width;
			storedChar.metricHeight = storedChar.height;
			storedChar.horiBearingX = 0;
			storedChar.horiBearingY = storedChar.height;
			storedChar.horiAdvance = diagram->width;
			storedChar.vertBearingX = diagram->width;
			storedChar.vertBearingY = 0;
			storedChar.vertAdvance = diagram->height;
			storedChar.inkMinX = 0.0f;
			storedChar.inkMinY = 0.0f;
			storedChar.inkMaxX = static_cast<float>(diagram->width);
			storedChar.inkMaxY = static_cast<float>(diagram->height);
			processSvgShapes(storedChar, std::span<const svgtiny_shape>(diagram->shape, diagram->shape_count), args);
			output.storedCharacters.insert(0, storedChar);
			break;
		}
		default: break;
	}

}

void SdfGenerationContext::processSvg(StoredVectorImage& output, const QByteArray& buff, const SDFGenerationArguments& args)
{
	SvgDiagramPtr diagram = parseSvgDiagram(buff);
	output.version = StoredVectorImage::CURRENT_VERSION;
	output.type = args.type;
	output.distType = args.distType;
	output.setImageFormat(args.imageFormat);
	switch (args.svgTreatment) {
		case SeparateShapes: {
			throw std::runtime_error("Separate shapes are not supported for a StoredVectorImage output!");
		}
		case ShapesAllInOne: {
			output.logicalWidth = static_cast<float>(diagram->width);
			output.logicalHeight = static_cast<float>(diagram->height);
			output.logicalX = 0.0f; // We don't get this from tinysvg!
			output.logicalY = 0.0f; // We don't get this from tinysvg!
			processSvgShapes(output,std::span<const svgtiny_shape>(diagram->shape, diagram->shape_count), args);
			if(output.logicalWidth <= 0.0f) output.logicalWidth = output.maxX - output.minX;
			if(output.logicalHeight <= 0.0f) output.logicalHeight = output.maxY - output.minY;
			output.aspectRatio = output.logicalHeight > 0.0f ? output.logicalWidth / output.logicalHeight : 1.0f;
			break;
		}
		default: break;
	}
}

void SdfGenerationContext::processSvgShape(StoredCharacter& output, const svgtiny_shape& shape, const SDFGenerationArguments& args, bool isFirstShape)
{
	if(!shape.path) return;
	output.valid = true;
	decompositionContext.clear();
	decomposeSvgShape(decompositionContext, shape, isFirstShape);
	//decompositionContext.orientContours();
	processOutlineGlyphEnd(output,args,false);
}

void SdfGenerationContext::processSvgShape(StoredVectorImage& output, const svgtiny_shape& shape, const SDFGenerationArguments& args, bool isFirstShape)
{
	if(!shape.path) return;
	decompositionContext.clear();
	decomposeSvgShape(decompositionContext, shape, isFirstShape);
	//decompositionContext.orientContours();
	processOutlineGlyphEnd(output,args,false);
	if(output.logicalWidth <= 0.0f) output.logicalWidth = output.maxX - output.minX;
	if(output.logicalHeight <= 0.0f) output.logicalHeight = output.maxY - output.minY;
	output.aspectRatio = output.logicalHeight > 0.0f ? output.logicalWidth / output.logicalHeight : 1.0f;
}

void SdfGenerationContext::processSvgShapes(StoredCharacter& output, const std::span<const svgtiny_shape>& shapes, const SDFGenerationArguments& args)
{
	bool isValid = false;
	for(const auto& it : shapes) {
		isValid = isValid || (it.path != nullptr);
	}
	output.valid = isValid;
	if(!isValid) return;
	decompositionContext.clear();
	bool isFirstShape = true;
	for(const auto& it : shapes) {
		if(it.path) decomposeSvgShape(decompositionContext, it, isFirstShape);
		isFirstShape = false;
	}
	//decompositionContext.orientContours();
	processOutlineGlyphEnd(output,args,false);
}

void SdfGenerationContext::processSvgShapes(StoredVectorImage& output, const std::span<const svgtiny_shape>& shapes, const SDFGenerationArguments& args)
{
	bool isValid = false;
	for(const auto& it : shapes) {
		isValid = isValid || (it.path != nullptr);
	}
	if(!isValid) throw std::runtime_error("SVG contains no path data to process.");
	decompositionContext.clear();
	bool isFirstShape = true;
	for(const auto& it : shapes) {
		if(it.path) decomposeSvgShape(decompositionContext, it, isFirstShape);
		isFirstShape = false;
	}
	processOutlineGlyphEnd(output,args,false);
}

void SdfGenerationContext::decomposeSvgShape(FontOutlineDecompositionContext& decompositionContext, const svgtiny_shape& shape, bool isFirstShape)
{
	if(!shape.path) return;
	(void)isFirstShape;
	for (unsigned int i = 0; i < shape.path_length; ) {
		switch ( static_cast<int>(shape.path[i]) ) {
			case svgtiny_PATH_MOVE:
				decompositionContext.moveTo(glm::fvec2(shape.path[i + 1],shape.path[i + 2]), true );
				i += 3;
				break;
			case svgtiny_PATH_CLOSE:
				decompositionContext.closeShape(true);
				i += 1;
				break;
			case svgtiny_PATH_LINE:
				decompositionContext.lineTo( glm::fvec2(shape.path[i + 1],shape.path[i + 2]) );
				i += 3;
				break;
			case svgtiny_PATH_BEZIER:
				decompositionContext.cubicTo(
					glm::fvec2(shape.path[i + 1],shape.path[i + 2]),
					glm::fvec2(shape.path[i + 3],shape.path[i + 4]),
					glm::fvec2(shape.path[i + 5],shape.path[i + 6])
					);
				i += 7;
				break;
			default:
				throw std::runtime_error("Uh-oh, something went wrong while processing the SVG shape!");
		}
	}
}
