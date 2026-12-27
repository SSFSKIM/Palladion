// What of a fill a thing that lets nothing through leaves where it stands `t` off. Near by it takes the more the nearer it is, and
// past kNoMore times the reach nothing. In between it comes to that over a stretch: were it to end at once, the few heights that
// a frame's rays have would each end somewhere else, and a wide shade would go down in as many stairs. A wall's foot gets as
// much by this as by an end at the reach itself.
static const float kNoMore = 16.0 / 13.0;
float leaves(float t, float reach) {
    const float x = t / reach;
    return saturate(max(.5 * x, .35 + (x - .7) * 1.224638));
}
