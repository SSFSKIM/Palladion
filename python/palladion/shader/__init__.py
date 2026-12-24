"""palladion.shader — what an author writes in Slang, in a scene (C12 N6): a texture a shader makes, and an effect done to
the picture. The language's side is shaders/package/palladion/shader.slang."""

from .effects import ShaderEffect, ShaderSampler, ShaderTexture

__all__ = ["ShaderEffect", "ShaderSampler", "ShaderTexture"]
