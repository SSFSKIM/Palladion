import palladion as P
scene = P.Scene(fps=30)
ax = P.ThreeDAxes(names=("x", "y", "z"), numbers=True)
hill = ax.plot_surface(lambda x, y: 3*P.expr.exp(-(x*x + y*y)/6))
scene.add(ax, hill)
scene.wait(1)
if __name__ == "__main__": P.run(scene)
