// This file was copied from the bsnes project.

// This is the license info, from ruby.hpp:

/*
  ruby
  version: 0.08 (2011-11-25)
  license: public domain
 */

#ifndef __NO_OPENGL

#include "OpenGL.h"
#include <SDL3/SDL.h>
#include "../Engine/Yaml.h"

#include "Logger.h"
#include "Surface.h"
#include "FileMap.h"

namespace OpenXcom
{

bool OpenGL::checkErrors = true;

std::string strGLError(GLenum glErr)
{
	std::string err;

	switch(glErr)
	{
	case GL_INVALID_ENUM:
		err = "GL_INVALID_ENUM";
		break;
	case GL_INVALID_VALUE:
		err = "GL_INVALID_VALUE";
		break;
	case GL_INVALID_OPERATION:
		err = "GL_INVALID_OPERATION";
		break;
	case GL_STACK_OVERFLOW:
		err = "GL_STACK_OVERFLOW";
		break;
	case GL_STACK_UNDERFLOW:
		err = "GL_STACK_UNDERFLOW";
		break;
	case GL_OUT_OF_MEMORY:
		err = "GL_OUT_OF_MEMORY";
		break;
	case GL_NO_ERROR:
		err = "No error! How did you even reach this code?";
		break;
	default:
		err = "Unknown error code!";
		break;
	}

	return err;
}

#ifndef __APPLE__
PFNGLCREATEPROGRAMPROC glCreateProgram = 0;
PFNGLDELETEPROGRAMPROC glDeleteProgram = 0;
PFNGLUSEPROGRAMPROC glUseProgram = 0;
PFNGLISPROGRAMPROC glIsProgram = 0;
PFNGLISSHADERPROC glIsShader = 0;
PFNGLCREATESHADERPROC glCreateShader = 0;
PFNGLDELETESHADERPROC glDeleteShader = 0;
PFNGLSHADERSOURCEPROC glShaderSource = 0;
PFNGLCOMPILESHADERPROC glCompileShader = 0;
PFNGLATTACHSHADERPROC glAttachShader = 0;
PFNGLDETACHSHADERPROC glDetachShader = 0;
PFNGLGETATTACHEDSHADERSPROC glGetAttachedShaders = 0;
PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog = 0;
PFNGLGETPROGRAMIVPROC glGetProgramiv = 0;
PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog = 0;
PFNGLGETSHADERIVPROC glGetShaderiv = 0;
PFNGLLINKPROGRAMPROC glLinkProgram = 0;
PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation = 0;
PFNGLUNIFORM1IPROC glUniform1i = 0;
PFNGLUNIFORM2FVPROC glUniform2fv = 0;
PFNGLUNIFORM4FVPROC glUniform4fv = 0;
#endif

void OpenGL::resize(unsigned width, unsigned height)
{
	if (gltexture && width == iwidth && height == iheight)
	{
		glBindTexture(GL_TEXTURE_2D, gltexture);
		return;
	}
	if (gltexture == 0)
	{
		glGenTextures(1, &gltexture);
		glErrorCheck();
	}

	iwidth = width;
	iheight = height;

	glBindTexture(GL_TEXTURE_2D, gltexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16, width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
	glErrorCheck();
}

void OpenGL::clear() {
	glClearColor(0.0, 0.0, 0.0, 1.0);
	glErrorCheck();
	glClear(GL_COLOR_BUFFER_BIT);
	glErrorCheck();
}

void OpenGL::refresh(const SDL_Surface *surface, bool smooth, unsigned inwidth, unsigned inheight, unsigned outwidth, unsigned outheight, int topBlackBand, int bottomBlackBand, int leftBlackBand, int rightBlackBand, Pass pass)
{
	while (glGetError() != GL_NO_ERROR); // clear possible error from who knows where
	// #399. A curved shader must warp the HUD and the 3D view together.
	// Keep the composed frame on the GPU. Allocation is per size, never per frame.
	const bool composed = pass == Pass::Composed;
	if (composed)
	{
		if (!composedTexture) glGenTextures(1, &composedTexture);
		glBindTexture(GL_TEXTURE_2D, composedTexture);
		if (composedWidth != inwidth || composedHeight != inheight)
		{
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, inwidth, inheight, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
			composedWidth = inwidth;
			composedHeight = inheight;
		}
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, leftBlackBand, bottomBlackBand, inwidth, inheight);
		if (glGetError() != GL_NO_ERROR)
		{
			// Leave the complete, unfiltered frame visible on limited hardware.
			glBindTexture(GL_TEXTURE_2D, gltexture);
			return;
		}
	}
	const unsigned texWidth = composed ? inwidth : iwidth, texHeight = composed ? inheight : iheight;
	clear();
	if (shader_support && glprogram && pass != Pass::Unfiltered)
	{
		glUseProgram(glprogram);
		glErrorCheck();
		GLint location;

		float inputSize[2] = { (float)inwidth, (float)inheight };
		location = glGetUniformLocation(glprogram, "rubyInputSize");
		glUniform2fv(location, 1, inputSize);

		float outputSize[2] = { (float)outwidth, (float)outheight };
		location = glGetUniformLocation(glprogram, "rubyOutputSize");
		glUniform2fv(location, 1, outputSize);

		float textureSize[2] = { (float)texWidth, (float)texHeight };
		location = glGetUniformLocation(glprogram, "rubyTextureSize");
		glUniform2fv(location, 1, textureSize);
		glErrorCheck();
    }

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);

	glErrorCheck();

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, outwidth, 0, outheight, -1.0, 1.0);
	glViewport(0, 0, outwidth, outheight);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();

	glErrorCheck();

	if (!composed)
	{
		glPixelStorei(GL_UNPACK_ROW_LENGTH, surface->pitch / sizeof(Uint32));
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, iwidth, iheight, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, surface->pixels);
	}
	// The framebuffer copy starts at the bottom, SDL's buffer at the top.
	const float top = composed ? 1.0f : 0.0f, direction = composed ? -1.0f : 1.0f;

	//OpenGL projection sets 0,0 as *bottom-left* of screen.
	//therefore, below vertices flip image to support top-left source.
	//texture range = x1:0.0, y1:0.0, x2:1.0, y2:1.0
	//vertex range = x1:0, y1:0, x2:width, y2:height
	if (leftBlackBand + rightBlackBand + topBlackBand + bottomBlackBand == 0)
	{
		double w = double(inwidth)  / double(texWidth)  * 2;
		double h = double(inheight) / double(texHeight) * 2;
		int u1 = 0;
		int u2 = outwidth * 2;
		int v1 = outheight;
		int v2 = - outheight;

		glBegin(GL_TRIANGLES);
		glTexCoord2f(0, top); glVertex3i(u1, v1, 0);
		glTexCoord2f(w, top); glVertex3i(u2, v1, 0);
		glTexCoord2f(0, top + direction * h); glVertex3i(u1, v2, 0);
		glEnd();
	}
	else
	{
		double w = double(inwidth)  / double(texWidth);
		double h = double(inheight) / double(texHeight);
		int u1 = leftBlackBand;
		int u2 = outwidth - rightBlackBand;
		int v1 = outheight - topBlackBand;
		int v2 = bottomBlackBand;

		glBegin(GL_TRIANGLE_STRIP);
		glTexCoord2f(0, top); glVertex3i(u1, v1, 0);
		glTexCoord2f(w, top); glVertex3i(u2, v1, 0);
		glTexCoord2f(0, top + direction * h); glVertex3i(u1, v2, 0);
		glTexCoord2f(w, top + direction * h); glVertex3i(u2, v2, 0);
		glEnd();
	}
	glErrorCheck();

	if (composed) glBindTexture(GL_TEXTURE_2D, gltexture);
    if (shader_support)
	{
		glUseProgram(0);
		glErrorCheck();
	}
}

bool OpenGL::set_shader(const char *source_yaml_filename)
{
	if (!shader_support) return false;

	if (glprogram)
	{
		glDeleteProgram(glprogram);
		glprogram = 0;
	}

	if (source_yaml_filename && source_yaml_filename[0] != '\0')
	{
		glprogram = glCreateProgram();
		if (glprogram == 0)
		{
			Log(LOG_ERROR) << "Failed to create GLSL shader program";
			return false;
		}
		{
			auto reader = FileMap::getYAML(source_yaml_filename);

			bool is_glsl;
			std::string language = reader["language"].readVal<std::string>();
			is_glsl = (language == "GLSL");


			linear = reader["linear"].readVal(false); // some shaders want texture linear interpolation and some don't
			std::string fragment_source = reader["fragment"].readVal<std::string>("");
			std::string vertex_source = reader["vertex"].readVal<std::string>("");

			if (is_glsl)
			{
				if (!fragment_source.empty()) set_fragment_shader(fragment_source.c_str());
				if (!vertex_source.empty()) set_vertex_shader(vertex_source.c_str());
			}
			else
			{
				Log(LOG_ERROR) << "Unexpected shader language \"" << language << "\"";
			}
		}
		glLinkProgram(glprogram);
		glErrorCheck();
		GLint linkStatus;
		glGetProgramiv(glprogram, GL_LINK_STATUS, &linkStatus);
		glErrorCheck();
		if (linkStatus != GL_TRUE)
		{
			GLint infoLogLength;
			glGetProgramiv(glprogram, GL_INFO_LOG_LENGTH, &infoLogLength);
			glErrorCheck();
			if (infoLogLength == 0)
			{
				Log(LOG_ERROR) << "OpenGL shader link failed: No log returned from driver";
			}
			else
			{
				GLchar *infoLog = new GLchar[infoLogLength];
				glGetProgramInfoLog(glprogram, infoLogLength, NULL, infoLog);
				glErrorCheck();

				Log(LOG_ERROR) << "OpenGL shader link failed \"" << infoLog << "\"";

				delete[] infoLog;
			}
			glDeleteProgram(glprogram);
			glErrorCheck();
			glprogram = 0;
		}
	}
	return glprogram != 0;
}

static GLuint createShader(GLenum type, const char *source)
{
	GLuint shader = glCreateShader(type);
	glErrorCheck();
	glShaderSource(shader, 1, &source, 0);
	glErrorCheck();
	glCompileShader(shader);
	glErrorCheck();

	GLint compileSuccess;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &compileSuccess);
	glErrorCheck();
	if (compileSuccess != GL_TRUE)
	{
		GLint infoLogLength;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &infoLogLength);
		glErrorCheck();
		if (infoLogLength == 0)
		{
			Log(LOG_ERROR) << "OpenGL shader compilation failed: No log returned from driver";
		}
		else
		{
			GLchar *infoLog = new GLchar[infoLogLength];
			glGetShaderInfoLog(shader, infoLogLength, NULL, infoLog);
			glErrorCheck();

			Log(LOG_ERROR) << "OpenGL shader compilation failed: \"" << infoLog << "\"";

			delete[] infoLog;
		}
		glDeleteShader(shader);
		glErrorCheck();
		shader = 0;
	}

	return shader;
}

void OpenGL::set_fragment_shader(const char *source)
{
	GLint fragmentshader = createShader(GL_FRAGMENT_SHADER, source);
	if (fragmentshader)
	{
		glAttachShader(glprogram, fragmentshader);
		glErrorCheck();
		glDeleteShader(fragmentshader);
	}
}

void OpenGL::set_vertex_shader(const char *source)
{
	GLint vertexshader = createShader(GL_VERTEX_SHADER, source);
	if (vertexshader)
	{
		glAttachShader(glprogram, vertexshader);
		glErrorCheck();
		glDeleteShader(vertexshader);
	}
}

void OpenGL::init(int w, int h)
{
	//disable unused features
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_POLYGON_SMOOTH);
	glDisable(GL_STENCIL_TEST);
	glErrorCheck();

	//enable useful and required features
	glEnable(GL_DITHER);
	glEnable(GL_TEXTURE_2D);
	glErrorCheck();

    //bind shader functions
#ifndef __APPLE__
	glCreateProgram = (PFNGLCREATEPROGRAMPROC)SDL_GL_GetProcAddress("glCreateProgram");
	glDeleteProgram = (PFNGLDELETEPROGRAMPROC)SDL_GL_GetProcAddress("glDeleteProgram");
	glUseProgram = (PFNGLUSEPROGRAMPROC)SDL_GL_GetProcAddress("glUseProgram");
	glIsProgram = (PFNGLISPROGRAMPROC)SDL_GL_GetProcAddress("glIsProgram");
	glIsShader = (PFNGLISSHADERPROC)SDL_GL_GetProcAddress("glIsShader");
	glCreateShader = (PFNGLCREATESHADERPROC)SDL_GL_GetProcAddress("glCreateShader");
	glDeleteShader = (PFNGLDELETESHADERPROC)SDL_GL_GetProcAddress("glDeleteShader");
	glShaderSource = (PFNGLSHADERSOURCEPROC)SDL_GL_GetProcAddress("glShaderSource");
	glCompileShader = (PFNGLCOMPILESHADERPROC)SDL_GL_GetProcAddress("glCompileShader");
	glAttachShader = (PFNGLATTACHSHADERPROC)SDL_GL_GetProcAddress("glAttachShader");
	glDetachShader = (PFNGLDETACHSHADERPROC)SDL_GL_GetProcAddress("glDetachShader");
	glGetAttachedShaders = (PFNGLGETATTACHEDSHADERSPROC)SDL_GL_GetProcAddress("glGetAttachedShaders");
	glGetProgramiv = (PFNGLGETPROGRAMIVPROC)SDL_GL_GetProcAddress("glGetProgramiv");
	glGetProgramInfoLog = (PFNGLGETPROGRAMINFOLOGPROC)SDL_GL_GetProcAddress("glGetProgramInfoLog");
	glGetShaderiv = (PFNGLGETSHADERIVPROC)SDL_GL_GetProcAddress("glGetShaderiv");
	glGetShaderInfoLog = (PFNGLGETSHADERINFOLOGPROC)SDL_GL_GetProcAddress("glGetShaderInfoLog");
	glLinkProgram = (PFNGLLINKPROGRAMPROC)SDL_GL_GetProcAddress("glLinkProgram");
	glGetUniformLocation = (PFNGLGETUNIFORMLOCATIONPROC)SDL_GL_GetProcAddress("glGetUniformLocation");
	glUniform1i = (PFNGLUNIFORM1IPROC)SDL_GL_GetProcAddress("glUniform1i");
	glUniform2fv = (PFNGLUNIFORM2FVPROC)SDL_GL_GetProcAddress("glUniform2fv");
	glUniform4fv = (PFNGLUNIFORM4FVPROC)SDL_GL_GetProcAddress("glUniform4fv");

	shader_support = glCreateProgram && glDeleteProgram && glUseProgram && glCreateShader
	&& glDeleteShader && glShaderSource && glCompileShader && glAttachShader
	&& glDetachShader && glLinkProgram && glGetUniformLocation && glIsProgram && glIsShader
	&& glUniform1i && glUniform2fv && glUniform4fv && glGetAttachedShaders
	&& glGetShaderiv && glGetShaderInfoLog && glGetProgramiv && glGetProgramInfoLog;
#else
	shader_support = true;
#endif
	if (shader_support)
	{
		if (glprogram) {
			if (glIsProgram(glprogram))
			{
				glDeleteProgram(glprogram);
				glErrorCheck();
			}
		}
		glprogram = glCreateProgram();
		glErrorCheck();
	}

	//create surface texture
	resize(w, h);
}

void OpenGL::setVSync(bool sync)
{
	if (!SDL_GL_SetSwapInterval(sync ? 1 : 0))
	{
		Log(LOG_DEBUG) << "OpenGL swap interval: " << SDL_GetError();
	}
}

void OpenGL::term()
{
	if (composedTexture)
	{
		glDeleteTextures(1, &composedTexture);
		composedTexture = composedWidth = composedHeight = 0;
	}
	if (gltexture) {
		glDeleteTextures(1, &gltexture);
		glErrorCheck();
		gltexture = 0;
	}

	if (glprogram) {
		glDeleteProgram(glprogram);
		glprogram = 0;
	}

	iwidth = iheight = 0;
}

OpenGL::OpenGL() : gltexture(0), glprogram(0), linear(false), shader_support(false), iwidth(0), iheight(0)
{
}

OpenGL::~OpenGL()
{
	term();
}

}

#endif
