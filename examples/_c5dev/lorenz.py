import numpy as np
import palladion as P
p = np.array([1., 1., 1.]); pts = []
for _ in range(4000):
    pts.append(p)
    f = lambda q: np.array([10*(q[1]-q[0]), q[0]*(28-q[2])-q[1], q[0]*q[1]-8/3*q[2]])
    k = f(p); p = p + .01*f(p + .005*k)
pts = np.array(pts)*.13 - (0, 0, 3)
scene = P.Scene(fps=60, camera=P.Camera(distance=18, fov=30*P.DEGREES))
c = P.Curve3D(pts, thickness=.02, color=P.TEAL)
z = P.Curve3D([(-3,-3,-2),(-1,-3,-2),(-1,-3,0),(1,-3,0),(1,-2.5,2),(2,-3,2)], thickness=.12, color=P.RED)
loop = P.Curve3D([(3,-3,-1),(4,-3,-1),(4,-3,1),(3,-3,1)], thickness=.08, color=P.YELLOW, closed=True)
scene.play(P.Create(c, run_time=4, rate_func=P.linear), P.Create(z, run_time=4, rate_func=P.linear), P.Create(loop, run_time=3))
scene.play(P.FadeOut(c))
if __name__ == "__main__": P.run(scene)
