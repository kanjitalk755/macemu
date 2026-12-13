// gl_ext.h - Minimal OpenGL extension entry points for FBO on desktop
// (C) 2026 RandoOnSteam (battlemageloveryt@gmail.com)
// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef GFXACCEL_GL_EXT_H
#define GFXACCEL_GL_EXT_H

#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>

static inline void gfx_gl_drain_errors(void)
{
	while (glGetError() != GL_NO_ERROR) {
	}
}

struct GfxGLExt {
	void (APIENTRY *GenFramebuffers)(GLsizei, GLuint *);
	void (APIENTRY *DeleteFramebuffers)(GLsizei, const GLuint *);
	void (APIENTRY *BindFramebuffer)(GLenum, GLuint);
	void (APIENTRY *FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
	void (APIENTRY *GenRenderbuffers)(GLsizei, GLuint *);
	void (APIENTRY *DeleteRenderbuffers)(GLsizei, const GLuint *);
	void (APIENTRY *BindRenderbuffer)(GLenum, GLuint);
	void (APIENTRY *RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
	void (APIENTRY *FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
	GLenum (APIENTRY *CheckFramebufferStatus)(GLenum);
	void (APIENTRY *GenerateMipmap)(GLenum);
	void (APIENTRY *ActiveTexture)(GLenum);
	void (APIENTRY *MultiTexCoord2f)(GLenum, GLfloat, GLfloat);
	void (APIENTRY *MultiTexCoord4f)(GLenum, GLfloat, GLfloat, GLfloat, GLfloat);
	void (APIENTRY *SecondaryColor3f)(GLfloat, GLfloat, GLfloat);
	void (APIENTRY *BlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
	void (APIENTRY *FogCoordf)(GLfloat);
	bool fbo;
	bool multitex;
};

GfxGLExt &gfx_gl_ext(void);
void gfx_gl_ext_reset(void);
int RaveGLRenderPassActive(void);

static inline void gfx_gl_reset_2d_blit_state(void)
{
	GfxGLExt &ext = gfx_gl_ext();
	if (ext.multitex) {
		ext.ActiveTexture(GL_TEXTURE1);
		glDisable(GL_TEXTURE_2D);
		ext.ActiveTexture(GL_TEXTURE0);
	}
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_COLOR_SUM);
	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

#endif
