#pragma once
using namespace palladion;
using namespace palladion::render::regions;
using D = std::array<double,16>;
D mul(D a, const scene::Mat4& b) {
  D out{};
  for(int j=0;j<4;++j) for(int i=0;i<4;++i) for(int k=0;k<4;++k) out[4*j+i]+=a[k*4+i]*b[4*j+k];
  return out;
}
scene::Mat4 matrix(const scene::CameraStep& c, const scene::Mat4& model) {
  D p{};
  double n=c.near,f=c.far;
  p[5]=1/std::tan(double(c.vertical_fov)/2);
  p[0]=p[5]/(16./9);
  p[10]=n/(f-n); p[14]=n*f/(f-n); p[11]=-1;
  auto m=mul(mul(p,c.view_from_world), model);
  scene::Mat4 out;
  std::copy(m.begin(),m.end(),out.begin());
  return out;
}
