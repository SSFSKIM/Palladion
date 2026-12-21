// Two exact half-pixel masks. An isolated child with only ONE edge
// must become complex in its parent. No cap or gradient involved.
void controls(){
    auto a=halfCase(false),b=halfCase(true);
    require(a[0]==255&&a[1]==255&&a[2]==255&&a[3]==191,"lost abutment control");
    // Black at 1/2 opacity over two opaque reds. Averaging before
    // the last over crosses the first RGBA8 rounding boundary.
    require(b[0]==1&&b[1]==1&&b[2]==0&&b[3]==0,"lost half-up control");
    cout<<"groupControls abut=255/255/255/191 rounding=1/1/0/0\n";
}
