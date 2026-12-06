#ifndef _SHADOWBLIT_H
#define _SHADOWBLIT_H

#define SBLIT_COMPAREBUF_READ   (1<<0)      /* read from comparebuffer */
#define SBLIT_COMPAREBUF_WRITE  (1<<1)      /* write to comparebuffer  */

long shadowblit(
    void *dst,          /* vram                         */
    const void *src,    /* framebuffer                  */
    void *old,          /* comparebuffer, can be null   */
    long width,
    long height,
    long src_pitch,
    long dst_pitch,
    long flags);

#endif /* _SHADOWBLIT_H */
