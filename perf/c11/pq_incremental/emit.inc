  // Stroke joins can retract only their last vertex, and then
  // immediately replace it. Keep that vertex in full precision.
  Result* output_=nullptr;
  V2 first_{},pending_{};
  size_t count_=0;
  Point start_{},cur_{};
  bool begun_=false;
  void line(Point p) {
    if (!(cur_==p)) {
      if (!begun_) {
        output_->starts.push_back(uint32_t(output_->size()));
        output_->endpoints.push_back(cur_);
        begun_=true;
      }
      output_->endpoints.push_back(p);
    } else {
      // Identity affine with +0 translations canonicalizes zero.
      // Reject any unsupported arithmetic that would split the join.
      if (begun_ && std::memcmp(&cur_,&p,sizeof p)) throw std::runtime_error("signed zero");
      ++output_->cost.collapses;
    }
    cur_=p;
  }
  void commit(V2 q,bool first) {
    Point p{float(q.x),float(q.y)};
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
      throw std::range_error("stroke: the outline leaves float's range");
    p=Affine{}.apply(p); // as in flatten of a device stroke
    output_->box.add(p.x,p.y);
    ++output_->cost.points;
    if (first) {
      start_=cur_=p;
      begun_=false;
    } else line(p);
  }
  void emit(V2 q) {
    if (count_==0) first_=q;
    if (count_==2) commit(first_,true);
    if (count_>=2) commit(pending_,false);
    pending_=q;
    ++count_;
  }
  void replace(V2 q) {
    if (!count_) throw std::logic_error("no endpoint to replace");
    if (count_==1) first_=q;
    pending_=q;
    ++output_->cost.corrected;
  }
  void flush(Result& out) {
    if (count_>=3) {
      commit(pending_,false);
      line(start_);
      ++out.cost.ends;
      out.cost.peak_chain=std::max<uint64_t>(out.cost.peak_chain,count_);
    }
    count_=0;
  }
